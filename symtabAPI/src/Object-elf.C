/*
 * See the dyninst/COPYRIGHT file for copyright information.
 * 
 * We provide the Paradyn Tools (below described as "Paradyn")
 * on an AS IS basis, and do not warrant its validity or performance.
 * We reserve the right to update, modify, or discontinue this
 * software at any time.  We shall have no obligation to supply such
 * updates or modifications or any other form of support to you.
 * 
 * By your use of Paradyn, you understand and agree that we (or any
 * other person or entity with proprietary rights in Paradyn) are
 * under no obligation to provide either maintenance services,
 * update services, notices of latent defects, or correction of
 * defects for Paradyn.
 * 
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 * 
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/************************************************************************
 * $Id: Object-elf.C,v 1.54 2008/11/03 15:19:25 jaw Exp $
 * Object-elf.C: Object class for ELF file format
 ************************************************************************/

#include "common/src/vgannotations.h"
#include "unaligned_memory_access.h"
#include <dwarf_cu_info.h>

#include "Type.h"
#include "Variable.h"
#include "Object.h"

#include "Function.h"

#include "debug.h"

#include "emitElf.h"

#include "dwarfWalker.h"
#include "dwarfFrameParser.h"

#include "Object-elf.h"
#include "eh_frame.h"
#include "plt_stubs.h"
#include "riscv_extensions.h"

using namespace Dyninst;
using namespace Dyninst::SymtabAPI;
using namespace Dyninst::DwarfDyninst;
using namespace std;

#if !defined(_Object_elf_h_)
#error "Object-elf.h not #included"
#endif

#include "dwarf.h"
#include <dwarf_names.h>

//#include "symutil.h"
#if defined(TIMED_PARSE)
#include <sys/time.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iomanip>
#include <iterator>
#include <map>
#include <string>

#include <fstream>
#include <boost/filesystem.hpp>
#include <boost/optional.hpp>

#include "SymReader.h"
#include <endian.h>

// add some space to avoid looking for functions in data regions
#define EXTRA_SPACE 8

bool ObjectELF::truncateLineFilenames = false;

std::vector<Symbol *> opdsymbols_;

void (*dwarf_err_func)(const char *);   // error callback for dwarf errors

static bool pdelf_check_ehdr(Elf_X &elf) {
    // Elf header integrity check

    // This implies a valid header is a header for an executable, a shared object
    // or a relocatable file (e.g .o) and it either has section headers or program headers

    return ((elf.e_type() == ET_EXEC || elf.e_type() == ET_DYN || elf.e_type() == ET_REL) &&
            (((elf.e_shoff() != 0) && (elf.e_shnum() != 0))
             || ((elf.e_phoff() != 0) && (elf.e_phnum() != 0))
            )
    );
}

template <typename RelrT>
static std::vector<Offset> decodeRelrEntries(const RelrT *entries, size_t count) {
    std::vector<Offset> relocs;
    Offset relAddr = 0;  // last address added
    for (size_t i = 0; i < count; ++i) {
        RelrT entry = entries[i];
        if ((entry & 1) == 0) {
            relAddr = static_cast<Offset>(entry);  // even entry: an address
            relocs.push_back(relAddr);
        } else {
            // odd entry: a bitmap for the (8 * sizeof - 1) words after relAddr
            auto lastBitRelAddr = relAddr + sizeof(RelrT) * (8 * sizeof(RelrT) - 1);
            // skip bit 0 (the tag), add an address for every other set bit
            while (entry >>= 1) {
                relAddr += sizeof(RelrT);
                if (entry & 1)
                    relocs.push_back(relAddr);
            }
            relAddr = lastBitRelAddr;
        }
    }
    return relocs;
}

const char *pdelf_get_shnames(Elf_X *elf) {
    const char *result = NULL;
    size_t shstrndx = elf->e_shstrndx();
    // NULL on failure
    if (shstrndx >= elf->e_shnum()) return result;
    Elf_X_Shdr &shstrscn = elf->get_shdr(shstrndx);
    if (shstrscn.isValid()) {
        Elf_X_Data shstrdata = shstrscn.get_data();
        if (shstrdata.isValid())
            result = shstrdata.get_string();
    }
    return result;
}

//
// SectionHeaderSortFunction
//
// Compare function for use with the Vector<T> sort method.
//
struct SectionHeaderSortFunction  {
    bool operator()(Elf_X_Shdr *hdr1, Elf_X_Shdr *hdr2) {
        return (hdr1->sh_addr() < hdr2->sh_addr());
    }
};

Region::perm_t getSegmentPerms(unsigned long flags) {
    if (flags == 7)
        return Region::RP_RWX;
    else if (flags == 6)
        return Region::RP_RW;
    else if (flags == 5)
        return Region::RP_RX;
    else
        return Region::RP_R;
}

Region::RegionType getSegmentType(unsigned long type, unsigned long flags) {
    if (type == PT_DYNAMIC)
        return Region::RT_DYNAMIC;
    if (flags == 7)
        return Region::RT_TEXTDATA;
    if (flags == 5)
        return Region::RT_TEXT;
    if (flags == 6)
        return Region::RT_DATA;
    return Region::RT_OTHER;
}

/* binary search to find the section starting at a particular address */
Elf_X_Shdr *ObjectELF::getRegionHdrByAddr(Offset addr) {
    unsigned end = allRegionHdrs.size() - 1, start = 0;
    unsigned mid = 0;
    while (start < end) {
        mid = start + (end - start) / 2;
        if (allRegionHdrs[mid]->sh_addr() == addr)
            return allRegionHdrs[mid];
        else if (allRegionHdrs[mid]->sh_addr() < addr)
            start = mid + 1;
        else
            end = mid;
    }
    if (allRegionHdrs[start]->sh_addr() == addr)
        return allRegionHdrs[start];
    return NULL;
}

/* binary search to find the index into the RegionHdrs vector
   of the section starting at a partidular address*/
int ObjectELF::getRegionHdrIndexByAddr(Offset addr) {
    int end = allRegionHdrs.size() - 1, start = 0;
    int mid = 0;
    while (start < end) {
        mid = start + (end - start) / 2;
        if (allRegionHdrs[mid]->sh_addr() == addr)
            return mid;
        else if (allRegionHdrs[mid]->sh_addr() < addr)
            start = mid + 1;
        else
            end = mid;
    }
    if (allRegionHdrs[start]->sh_addr() == addr)
        return start;
    return -1;
}

Elf_X_Shdr *ObjectELF::getRegionHdrByIndex(unsigned index) {
    if (index >= allRegionHdrs.size())
        return NULL;
    return allRegionHdrs[index];
}

/* Check if there is a section which belongs to the segment and update permissions of that section.
 * Return value indicates whether the segment has to be added to the list of regions*/
bool ObjectELF::isRegionPresent(Offset segmentStart, Offset segmentSize, unsigned segPerms) {
    bool present = false;
    for (unsigned i = 0; i < regions_.size(); i++) {
        if ((regions_[i]->getDiskOffset() >= segmentStart) &&
            ((regions_[i]->getDiskOffset() + regions_[i]->getDiskSize()) <= (segmentStart + segmentSize))) {
            present = true;
            regions_[i]->setRegionPermissions(getSegmentPerms(segPerms));
        }

    }
    return present;
}

Region::perm_t getRegionPerms(unsigned long flags) {
    if ((flags & SHF_WRITE) && !(flags & SHF_EXECINSTR))
        return Region::RP_RW;
    else if (!(flags & SHF_WRITE) && (flags & SHF_EXECINSTR))
        return Region::RP_RX;
    else if ((flags & SHF_WRITE) && (flags & SHF_EXECINSTR))
        return Region::RP_RWX;
    else
        return Region::RP_R;
}

// Older elf.h headers may not define RELR section/dynamic tag constants
#if !defined(SHT_RELR)
#define SHT_RELR 19
#endif
#if !defined(DT_RELRSZ)
#define DT_RELRSZ 35
#endif
#if !defined(DT_RELR)
#define DT_RELR 36
#endif
#if !defined(DT_RELRENT)
#define DT_RELRENT 37
#endif

Region::RegionType getRegionType(unsigned long type, unsigned long flags, const char *reg_name) {
    switch (type) {
        case SHT_DYNSYM:
            return Region::RT_DYNSYM;
        case SHT_SYMTAB:
            return Region::RT_SYMTAB;
        case SHT_STRTAB:
            return Region::RT_STRTAB;
        case SHT_REL:
            return Region::RT_REL;
        case SHT_RELA:
            return Region::RT_RELA;
        case SHT_RELR:
            return Region::RT_RELR;
        case SHT_NOBITS:
            //Darn it, Linux/PPC has the PLT as a NOBITS.  Can't just default
            // call this bss
            if (strcmp(reg_name, ".plt") == 0)
                return Region::RT_OTHER;
            else
                return Region::RT_BSS;
        case SHT_PROGBITS:
            if ((flags & SHF_EXECINSTR) && (flags & SHF_WRITE))
                return Region::RT_TEXTDATA;
            else if (flags & SHF_EXECINSTR)
                return Region::RT_TEXT;
            else
                return Region::RT_DATA;
        case SHT_DYNAMIC:
            return Region::RT_DYNAMIC;
        case SHT_HASH:
            return Region::RT_HASH;
        case SHT_GNU_versym:
            return Region::RT_SYMVERSIONS;
        case SHT_GNU_verdef:
            return Region::RT_SYMVERDEF;
        case SHT_GNU_verneed:
            return Region::RT_SYMVERNEEDED;
        default:
            return Region::RT_OTHER;
    }
}

#if !defined(EM_AARCH64)
#define EM_AARCH64 183
#endif

static Region::RegionType getRelTypeByElfMachine(Elf_X *localHdr) {
    Region::RegionType ret;
    switch (localHdr->e_machine()) {
        case EM_PPC:
        case EM_PPC64:
        case EM_X86_64:
        case EM_IA_64:
        case EM_AARCH64:
        case EM_AMDGPU:
        case EM_RISCV:
            ret = Region::RT_RELA;
            break;
        default:
            ret = Region::RT_REL;
            break;
    }
    return ret;
}

const char *EDITED_TEXT_NAME = ".edited.text";
const char* INIT_NAME        = ".init";
const char *INTERP_NAME = ".interp";
const char *FINI_NAME = ".fini";
const char *TEXT_NAME = ".text";
const char *BSS_NAME = ".bss";
const char *SYMTAB_NAME = ".symtab";
const char *STRTAB_NAME = ".strtab";
const char *SYMTAB_SHNDX_NAME = ".symtab_shndx";
const char *COMMENT_NAME = ".comment";
const char *OPD_NAME = ".opd"; // PPC64 Official Procedure Descriptors
// sections from dynamic executables and shared objects
const char *PLT_NAME = ".plt";
const char *REL_PLT_NAME = ".rela.plt"; // sparc-solaris
const char *REL_PLT_NAME2 = ".rel.plt";  // x86-solaris
const char *GOT_NAME = ".got";
const char *DYNSYM_NAME = ".dynsym";
const char *DYNSTR_NAME = ".dynstr";
const char *DATA_NAME = ".data";
const char *RO_DATA_NAME = ".ro_data";  // mips
const char *DYNAMIC_NAME = ".dynamic";
const char *EH_FRAME_NAME = ".eh_frame";
const char *EXCEPT_NAME = ".gcc_except_table";
const char *EXCEPT_NAME_ALT = ".except_table";
const char *MODINFO_NAME = ".modinfo";
const char *GNU_LINKONCE_THIS_MODULE_NAME = ".gnu.linkonce.this_module";
const char DEBUG_PREFIX[] = ".debug_";
const char ZDEBUG_PREFIX[] = ".zdebug_";


extern template
class Dyninst::SymtabAPI::emitElf<ElfTypes32>;

extern template
class Dyninst::SymtabAPI::emitElf<ElfTypes64>;

set<string> debugInfoSections = {SYMTAB_NAME, STRTAB_NAME};

// loaded_elf(): populate elf section pointers
// for EEL rewritten code, also populate "code_*_" members
bool ObjectELF::loaded_elf(Offset &txtaddr, Offset &dataddr,
                        Elf_X_Shdr *&bssscnp,
                        Elf_X_Shdr *&symscnp, Elf_X_Shdr *&strscnp,
                        Elf_X_Shdr *&rel_plt_scnp, Elf_X_Shdr *&plt_scnp,
                        Elf_X_Shdr *&got_scnp, Elf_X_Shdr *&dynsym_scnp,
                        Elf_X_Shdr *&dynstr_scnp, Elf_X_Shdr *&dynamic_scnp,
                        Elf_X_Shdr *&eh_frame, Elf_X_Shdr *&gcc_except,
                        Elf_X_Shdr *&interp_scnp, Elf_X_Shdr *&opd_scnp,
                        Elf_X_Shdr *&symtab_shndx_scnp,
                        bool) {
    std::map<std::string, int> secnNameMap;
    dwarf_err_func = err_func_;

    //Set object type
    int e_type = elfHdr->e_type();

    if (e_type == ET_DYN) {
	obj_type_ = ObjectType::SharedLib;
    } else if (e_type == ET_EXEC) {
	obj_type_ = ObjectType::Executable;
    } else if (e_type == ET_REL) {
	obj_type_ = ObjectType::RelocatableFile;
    }

    entryAddress_ = elfHdr->e_entry();

    no_of_sections_ = elfHdr->e_shnum();

    // ".shstrtab" section: string table for section header names
    const char *shnames = pdelf_get_shnames(elfHdr);
    if (shnames == NULL) {
        log_elferror(err_func_, ".shstrtab section");
        //return false;
    }

    // initialize Object members

    text_addr_ = 0; //ccw 23 jan 2002
    text_size_ = 0; //for determining if a mutation
    //falls within the text section
    //of a shared library

    elf_hash_addr_ = 0;
    gnu_hash_addr_ = 0;

    dynamic_offset_ = 0;
    dynamic_addr_ = 0;
    dynsym_addr_ = 0;
    dynsym_size_ = 0;
    dynstr_addr_ = 0;
    init_addr_ = 0;
    fini_addr_ = 0;
    got_addr_ = 0;
    got_size_ = 0;
    plt_addr_ = 0;
    plt_size_ = 0;
    symtab_addr_ = 0;
    strtab_addr_ = 0;
    plt_entry_size_ = 0;
    rel_plt_entry_size_ = 0;
    rel_plt_addr_ = 0;
    jmprel_addr_ = 0;
    pltgot_addr_ = 0;
    rel_plt_size_ = 0;
    rel_addr_ = 0;
    rel_size_ = 0;
    rel_entry_size_ = 0;
    relr_addr_ = 0;
    relr_size_ = 0;
    relr_entry_size_ = 0;
    dwarvenDebugInfo = false;

    txtaddr = 0;

    set<string> sectionsInOriginalBinary;

#if defined(TIMED_PARSE)
    struct timeval starttime;
  gettimeofday(&starttime, NULL);
#endif

    // Find pointer to dynamic section and interpreter section
    bool foundInterp = false;
    unsigned phdr_max_count = elfHdr->e_phnum();

    for (unsigned i = 0; i < phdr_max_count; i++) {
        Elf_X_Phdr &elfPhdr = elfHdr->get_phdr(i);
        if (elfPhdr.p_type() == PT_DYNAMIC) {
            dynamic_offset_ = elfPhdr.p_offset();
            dynamic_size_ = elfPhdr.p_memsz();
        } else if (elfPhdr.p_type() == PT_INTERP) {
            foundInterp = true;
        } else if (elfPhdr.p_type() == PT_LOAD) {
            hasProgramLoad_ = true;
        } else if (elfPhdr.p_type() == PT_RISCV_ATTRIBUTES) {
            riscv_attr_size_ = elfPhdr.p_filesz();
            riscv_attr_addr_ = elfPhdr.p_offset();
        }
    }

    bool foundDynamicSection = false;
    int dynamic_section_index = -1;
    unsigned int dynamic_section_type = 0;
    size_t dynamic_section_size = 0;
    for (auto i = 0UL; i < elfHdr->e_shnum(); ++i) {
        Elf_X_Shdr &scn = elfHdr->get_shdr(i);
        if (!scn.isValid()) {  // section is malformed
            continue;
        }
	if (scn.sh_type() != SHT_NOTE && scn.sh_type() != SHT_NOBITS
		&& scn.sh_flags() & SHF_ALLOC)  {
	    hasBitsAlloc_ = true;
	}
        if ((dynamic_offset_ != 0) && (scn.sh_offset() == dynamic_offset_)) {
            if (!foundDynamicSection) {
                dynamic_section_index = i;
                dynamic_section_size = scn.sh_size();
                dynamic_section_type = scn.sh_type();
                foundDynamicSection = true;
            } else {
                // If there are two or more sections with the same offset as the dynamic_offset,
                // use other fields to chose which one the the dynamic section
                if (dynamic_section_size == dynamic_size_ && dynamic_section_type == SHT_DYNAMIC) {
                    // We already have the right section
                } else if ((scn.sh_size() == dynamic_size_ && scn.sh_type() == SHT_DYNAMIC) ||
                           (scn.sh_size() == dynamic_size_)) {
                    // This section is a better match to be the dynamic section
                    // than the previous one!
                    dynamic_section_index = i;
                    dynamic_section_size = scn.sh_size();
                    dynamic_section_type = scn.sh_type();
                }
            }
        }
    }

    if (dynamic_section_index != -1) {
        Elf_X_Shdr &scn = elfHdr->get_shdr(dynamic_section_index);
        Elf_X_Data data = scn.get_data();
        Elf_X_Dyn dynsecData = data.get_dyn();
        // Ubuntu 12.04 - we have debug files with NOBITS dynamic sections.
        if (dynsecData.isValid()) {
            for (unsigned j = 0; j < dynsecData.count(); ++j) {
                switch (dynsecData.d_tag(j)) {
                    case DT_REL:
                        hasReldyn_ = true;
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        break;
                    case DT_RELA:
                        hasReladyn_ = true;
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        break;
                    case DT_RELR:
                        hasRelrdyn_ = true;
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        break;
                    case DT_JMPREL:
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        jmprel_addr_ = dynsecData.d_ptr(j);
                        break;
                    case DT_SYMTAB:
                    case DT_STRTAB:
                    case DT_VERSYM:
                    case DT_VERNEED:
                    case DT_VERDEF:
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        break;
                    case DT_HASH:
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        elf_hash_addr_ = dynsecData.d_ptr(j);
                        break;
                    case 0x6ffffef5: //DT_GNU_HASH (not defined on all platforms)
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        gnu_hash_addr_ = dynsecData.d_ptr(j);
                        break;
                    case DT_PLTGOT:
                        secAddrTagMapping[dynsecData.d_ptr(j)] = dynsecData.d_tag(j);
                        pltgot_addr_ = dynsecData.d_ptr(j);
                        break;
                    case DT_RELSZ:
                        secTagSizeMapping[DT_REL] = dynsecData.d_val(j);
                        break;
                    case DT_RELASZ:
                        secTagSizeMapping[DT_RELA] = dynsecData.d_val(j);
                        break;
                    case DT_RELRSZ:
                        secTagSizeMapping[DT_RELR] = dynsecData.d_val(j);
                        break;
                    case DT_PLTRELSZ:
                        secTagSizeMapping[DT_JMPREL] = dynsecData.d_val(j);
                        break;
                    case DT_STRSZ:
                        secTagSizeMapping[DT_STRTAB] = dynsecData.d_val(j);
                        break;
                    case DT_PLTREL:
                        if (dynsecData.d_val(j) == DT_REL)
                            hasRelplt_ = true;
                        else if (dynsecData.d_val(j) == DT_RELA)
                            hasRelaplt_ = true;
                        break;
		    case DT_FLAGS_1:
			hasPieFlag_ = dynsecData.d_val(j) & DF_1_PIE;
			break;
		    case DT_DEBUG:
			hasDtDebug_ = true;
			break;
                }
            }
        }
        dyn_hash_map<Offset, int>::iterator it = secAddrTagMapping.begin();
        while (it != secAddrTagMapping.end()) {
            int tag = it->second;
            switch (tag) {
                // Only sections with these tags are moved in the new rewritten binary
                case DT_REL:
                case DT_RELA:
                case DT_RELR:
                case DT_JMPREL:
                case DT_SYMTAB:
                case DT_STRTAB:
                case DT_VERSYM:
                case DT_VERNEED:
                case DT_VERDEF:
                case DT_HASH:
                case 0x6ffffef5: // DT_GNU_HASH (not defined on all platforms)

                    if (secTagSizeMapping.find(tag) != secTagSizeMapping.end()) {
                        vector<Offset> row;
                        row.push_back(it->first);
                        row.push_back(it->first + secTagSizeMapping[tag]);
                        moveSecAddrRange.push_back(row);
                    } else {
                        vector<Offset> row;
                        row.push_back(it->first);
                        row.push_back(it->first);
                        moveSecAddrRange.push_back(row);
                    }
                    break;
            }
            it++;
        }
    }

    hasNoteSection_ = false;

    const char *shnamesForDebugInfo = NULL;
    unsigned int elfHdrDbg_numSections = 0;
    unsigned int elfHdr_numSections = elfHdr->e_shnum();
    Elf_X *elfHdrDbg = dwarf->debugLinkFile();
    if (elfHdrDbg) {
        shnamesForDebugInfo = pdelf_get_shnames(elfHdrDbg);
        if (shnamesForDebugInfo == NULL) {
            log_elferror(err_func_, ".shstrtab section");
        }
        elfHdrDbg_numSections = elfHdrDbg->e_shnum();
    }

    for (unsigned int i = 0; i < elfHdr_numSections + elfHdrDbg_numSections; i++) {
        const char *name;

        bool isFromDebugFile = (i >= elfHdr_numSections);
        Elf_X_Shdr &scn = (!isFromDebugFile) ? elfHdr->get_shdr(i) :
                          elfHdrDbg->get_shdr(i - elfHdr_numSections);
        if (!scn.isValid()) { // section is malformed
            continue;
        }
        Elf_X_Shdr *scnp = &scn;

        if (!isFromDebugFile) {
            name = &shnames[scn.sh_name()];
            sectionsInOriginalBinary.insert(string(name));

            if (scn.sh_flags() & SHF_ALLOC) {
                DbgAddrConversion_t orig;
                orig.name = std::string(name);
                orig.orig_offset = scn.sh_addr();
                secnNameMap[orig.name] = DebugSectionMap.size();
                DebugSectionMap.push_back(orig);
            }
        } else {
            if (!shnamesForDebugInfo)
                break;
            name = &shnamesForDebugInfo[scn.sh_name()];

            std::string sname(name);
            std::map<std::string, int>::iterator s = secnNameMap.find(sname);
            if (s != secnNameMap.end()) {
                int j = (*s).second;
                DebugSectionMap[j].dbg_offset = scn.sh_addr();
                DebugSectionMap[j].dbg_size = scn.sh_size();
            }
            scn.setDebugFile(true);

            if (scn.sh_type() == SHT_NOBITS) {
                continue;
            }
        }

        if (scn.sh_type() == SHT_NOTE) {
            hasNoteSection_ = true;
        }


        //If the section appears in the memory image of a process address is given by
        // sh_addr()
        //otherwise this is zero and sh_offset() gives the offset to the first byte
        // in section.
        if (!scn.isFromDebugFile()) {
            allRegionHdrs.push_back(&scn);
            Elf_X_Data data = scn.get_data();
	    if (elfHdr->e_machine() == EM_PPC || elfHdr->e_machine() == EM_PPC64) {
	        if(strcmp(name, OPD_NAME) == 0 || strcmp(name, GOT_NAME) == 0) {
		    data.d_type(ELF_T_XWORD);
		    data.xlatetom(elfHdr->e_endian() ? ELFDATA2MSB : ELFDATA2LSB);
		}
		if(strcmp(name, TEXT_NAME) == 0 || strcmp(name, ".rodata") == 0||
		strcmp(name, INIT_NAME) == 0 || strcmp(name, FINI_NAME) == 0 ||
           (scn.sh_flags() & SHF_EXECINSTR)) {    data.d_type(ELF_T_WORD);
		    data.xlatetom(elfHdr->e_endian() ? ELFDATA2MSB : ELFDATA2LSB);
		}
	    }

            if (scn.sh_flags() & SHF_ALLOC) {
                // .bss, etc. have a disk size of 0
                unsigned long diskSize = (scn.sh_type() == SHT_NOBITS) ? 0 : scn.sh_size();

                Region *reg = new Region(i, name, scn.sh_addr(), diskSize,
                                         scn.sh_addr(), scn.sh_size(),
                                         ((char *) data.d_buf()),
                                         getRegionPerms(scn.sh_flags()),
                                         getRegionType(scn.sh_type(),
                                                       scn.sh_flags(),
                                                       name),
                                         true, ((scn.sh_flags() & SHF_TLS) != 0),
                                         scn.sh_addralign());
                reg->setFileOffset(scn.sh_offset());
                regions_.push_back(reg);
            } else {
                Region *reg = new Region(i, name, scn.sh_addr(), scn.sh_size(), 0, 0,
                                         ((char *) data.d_buf()),
                                         getRegionPerms(scn.sh_flags()),
                                         getRegionType(scn.sh_type(),
                                                       scn.sh_flags(),
                                                       name),
                                         false, ((scn.sh_flags() & SHF_TLS) != 0),
                                         scn.sh_addralign());

                reg->setFileOffset(scn.sh_offset());
                regions_.push_back(reg);
            }
        }

        // section-specific processing
        if (strcmp(name, EDITED_TEXT_NAME) == 0) {
            // EEL rewritten executable
            EEL = true;
            if (txtaddr == 0)
                txtaddr = scn.sh_addr();
            char *file_ptr = (char *) mf->base_addr();
            code_ptr_ = (char *) (void *) &file_ptr[scn.sh_offset() - EXTRA_SPACE];
            code_off_ = scn.sh_addr() - EXTRA_SPACE;
            code_len_ = scn.sh_size() + EXTRA_SPACE;
        }

        if (strcmp(name, TEXT_NAME) == 0) {
            text_addr_ = scn.sh_addr();
            text_size_ = scn.sh_size();

            if (txtaddr == 0)
                txtaddr = scn.sh_addr();

            // .o's don't have program headers, so these members need
            // to be populated here
            if (!elfHdr->e_phnum() && !code_len_) {
                // Populate code members
                code_ptr_ = reinterpret_cast<char *>(scn.get_data().d_buf());
                code_off_ = scn.sh_offset();
                code_len_ = scn.sh_size();
            }
        }
            /* The following sections help us find the PH entry that
       encompasses the data region. */
        else if (strcmp(name, DATA_NAME) == 0) {
            dataddr = scn.sh_addr();

            // .o's don't have program headers, so these members need
            // to be populated here
            if (!elfHdr->e_phnum() && !data_len_) {
                // Populate data members
                data_ptr_ = reinterpret_cast<char *>(scn.get_data().d_buf());
                data_off_ = scn.sh_offset();
                data_len_ = scn.sh_size();
            }
        } else if (strcmp(name, RO_DATA_NAME) == 0) {
            if (!dataddr) dataddr = scn.sh_addr();
        } else if (strcmp(name, GOT_NAME) == 0) {
            got_scnp = scnp;
            got_addr_ = scn.sh_addr();
            got_size_ = scn.sh_size();
            if (!dataddr) dataddr = scn.sh_addr();
        } else if (strcmp(name, BSS_NAME) == 0) {
            bssscnp = scnp;
            if (!dataddr) dataddr = scn.sh_addr();
        }
        else if (strcmp(name, SYMTAB_NAME) == 0) {
            if (!symscnp) {
                symscnp = scnp;
                symtab_addr_ = scn.sh_addr();
            }
        }  else if (strcmp(name, SYMTAB_SHNDX_NAME) == 0) {
            if (!symtab_shndx_scnp) {
                symtab_shndx_scnp = scnp;
            }
        } else if (strcmp(name, STRTAB_NAME) == 0) {
            if (!strscnp) {
                strscnp = scnp;
                strtab_addr_ = scn.sh_addr();
            }
        } else if (jmprel_addr_ != 0 && scn.sh_addr() == jmprel_addr_) {
            rel_plt_scnp = scnp;
            rel_plt_addr_ = scn.sh_addr();
            rel_plt_size_ = scn.sh_size();
            rel_plt_entry_size_ = scn.sh_entsize();
        }
        else if (strcmp(name, OPD_NAME) == 0) {
            opd_scnp = scnp;
            opd_addr_ = scn.sh_addr();
            opd_size_ = scn.sh_size();
        } else if (strcmp(name, PLT_NAME) == 0) {
            plt_scnp = scnp;
            plt_addr_ = scn.sh_addr();
            plt_size_ = scn.sh_size();
            if (getArch() == Dyninst::Arch_x86 || getArch() == Dyninst::Arch_x86_64) {
                //
                // On x86, the GNU linker purposefully sets the PLT
                // table entry size to an incorrect value to be
                // compatible with the UnixWare linker.  (See the comment
                // in the elf_i386_finish_dynamic_sections function of
                // the BFD library.)  The GNU linker sets this value to 4,
                // when it should be 16.
                //
                // I see no good way to determine this value from the
                // ELF section header information.  We can either (a) hard-code
                // the value that is used in the BFD library, or (b) compute
                // it by dividing the size of the PLT by the number of entries
                // we think should be in the PLT.  I'm not certain, but I
                // believe the PLT and the .rel.plt section should have the
                // same number of "real" entries (the x86 PLT has one extra entry
                // at the beginning).
                //
                // This code is applicable to any x86 system that uses the
                // GNU linker.  We currently only support Linux on x86 - if
                // we start supporting some other x86 OS that uses the GNU
                // linker in the future, it should be enabled for that platform as well.
                // Note that this problem does not affect the non-x86 platforms
                // that might use the GNU linker.
                //
                // Another potential headache in the future is if we support
                // some other x86 platform that has both the GNU linker and
                // some other linker.  (Does BSD fall into this category?)
                // If the two linkers set the entry size differently, we may
                // need to re-evaluate this code.
                plt_entry_size_ = 16;
            } else {
                plt_entry_size_ = scn.sh_entsize();
                if (getArch() == Dyninst::Arch_ppc32) {
                    if (scn.sh_flags() & SHF_EXECINSTR) {
                        // Old style executable PLT
                        if (!plt_entry_size_)
                            plt_entry_size_ = 8;
                        else {
                            if (plt_entry_size_ != 8)
                                create_printf("%s[%d]:  weird plt_entry_size_ is %u, not 8\n",
                                              FILE__, __LINE__, plt_entry_size_);
                        }

                    } else {
                        // New style secure PLT
                        plt_entry_size_ = 16;
                    }
                }
                else if (getArch() == Dyninst::Arch_riscv64) {
                    // ld writes the real size here -- elfnn-riscv.c sets
                    // sh_entsize from htab->plt_entry_size -- so the value read
                    // above is the one to use.  Sixteen is what the ordinary
                    // PLT uses, kept for anything that leaves the field empty.
                    if (!plt_entry_size_)  {
                        plt_entry_size_ = 16;
                    }
                }
            }
        } else if (strcmp(name, COMMENT_NAME) == 0) {
            /* comment section is a sequence of NULL-terminated strings. */

            Elf_X_Data data = scn.get_data();

            unsigned int index = 0;
            size_t size = data.d_size();
            char *buf = (char *) data.d_buf();
            while (buf && (index < size)) {
                string comment = buf + index;
                index += comment.size();
                if (comment.size() == 0) { // Skip NULL characters in the comment section
                    index++;
                }
            }
        } else if ((secAddrTagMapping.find(scn.sh_addr()) != secAddrTagMapping.end()) &&
                   secAddrTagMapping[scn.sh_addr()] == DT_SYMTAB) {
            is_dynamic_ = true;
            dynsym_scnp = scnp;
            dynsym_addr_ = scn.sh_addr();
            dynsym_size_ = scn.sh_size() / scn.sh_entsize();
        } else if ((secAddrTagMapping.find(scn.sh_addr()) != secAddrTagMapping.end()) &&
                   secAddrTagMapping[scn.sh_addr()] == DT_STRTAB) {
            dynstr_scnp = scnp;
            dynstr_addr_ = scn.sh_addr();
        } else if (strcmp(name, ".debug_info") == 0) {
            dwarvenDebugInfo = true;
            hasDebugSections_ = true;
        } else if (strncmp(name, DEBUG_PREFIX, sizeof(DEBUG_PREFIX) - 1) == 0
                || strncmp(name, ZDEBUG_PREFIX, sizeof(ZDEBUG_PREFIX) - 1) == 0)  {
            hasDebugSections_ = true;
        } else if (strcmp(name, EH_FRAME_NAME) == 0) {
            eh_frame = scnp;
        } else if ((strcmp(name, EXCEPT_NAME) == 0) ||
                   (strcmp(name, EXCEPT_NAME_ALT) == 0)) {
            gcc_except = scnp;
        } else if (strcmp(name, INTERP_NAME) == 0) {
            interp_scnp = scnp;
        } else if (strcmp(name, MODINFO_NAME) == 0) {
            hasModinfo_ = true;
        } else if (strcmp(name, GNU_LINKONCE_THIS_MODULE_NAME) == 0) {
            hasGnuLinkonceThisModule_ = true;
        } else if (scn.sh_type() == SHT_RISCV_ATTRIBUTES) {
            riscv_attr_size_ = scnp->get_data().d_size();
            riscv_attr_addr_ = scnp->sh_offset();
        } else if ((int) i == dynamic_section_index) {
            dynamic_scnp = scnp;
            dynamic_addr_ = scn.sh_addr();
        }
    }

    if (!symscnp || !strscnp) {
        isStripped = true;
        if (dynsym_scnp && dynstr_scnp) {
            symscnp = dynsym_scnp;
            strscnp = dynstr_scnp;
        }
    }

    loadAddress_ = 0x0;
#if defined(os_linux) || defined(os_freebsd)
    /**
   * If the virtual address of the first PT_LOAD element in the
   * program table is 0, Linux loads the shared object into any
   * free spot into the address space.  If the virtual address is
   * non-zero, it gets loaded only at that address.
   **/
    for (unsigned i = 0; i < elfHdr->e_phnum() && !loadAddress_; ++i) {
        Elf_X_Phdr &phdr = elfHdr->get_phdr(i);

        if (phdr.p_type() == PT_LOAD) {
            loadAddress_ = phdr.p_vaddr();
            break;
        }
    }
#endif

    // save a copy of region headers, maintaining order in section header table
    allRegionHdrsByShndx = allRegionHdrs;

    // sort the section headers by base address
    sort(allRegionHdrs.begin(), allRegionHdrs.end(), SectionHeaderSortFunction());

    for (unsigned j = 0; j < regions_.size(); j++) {
        if (secAddrTagMapping.find(regions_[j]->getDiskOffset()) != secAddrTagMapping.end()) {
            secTagRegionMapping[secAddrTagMapping[regions_[j]->getDiskOffset()]] = regions_[j];
        }
    }

    is_static_binary_ = isOnlyExecutable() && !foundInterp;

#if defined(TIMED_PARSE)
    struct timeval endtime;
  gettimeofday(&endtime, NULL);
  unsigned long lstarttime = starttime.tv_sec * 1000 * 1000 + starttime.tv_usec;
  unsigned long lendtime = endtime.tv_sec * 1000 * 1000 + endtime.tv_usec;
  unsigned long difftime = lendtime - lstarttime;
  double dursecs = difftime/(1000 );
  cout << "main loop of loaded elf took "<<dursecs <<" msecs" << endl;
#endif

    return true;
}

bool ObjectELF::is_offset_in_plt(Offset offset) const {
    return (offset > plt_addr_ && offset < plt_addr_ + plt_size_);
}

void ObjectELF::parseDynamic(Elf_X_Shdr *&dyn_scnp, Elf_X_Shdr *&dynsym_scnp,
                          Elf_X_Shdr *&dynstr_scnp) {
    Elf_X_Data data = dyn_scnp->get_data();
    Elf_X_Dyn dyns = data.get_dyn();
    int rel_scnp_index = -1;
    int relr_scnp_index = -1;

    for (unsigned i = 0; i < dyns.count(); ++i) {
        switch (dyns.d_tag(i)) {
            case DT_REL:
            case DT_RELA:
                /*found Relocation section*/
                rel_addr_ = (Offset) dyns.d_ptr(i);
                rel_scnp_index = getRegionHdrIndexByAddr(dyns.d_ptr(i));
                break;
            case DT_RELR:
                relr_addr_ = (Offset) dyns.d_ptr(i);
                relr_scnp_index = getRegionHdrIndexByAddr(dyns.d_ptr(i));
                break;
            case DT_JMPREL:
                rel_plt_addr_ = (Offset) dyns.d_ptr(i);
                break;
            case DT_PLTRELSZ:
                rel_plt_size_ = dyns.d_val(i);
                break;
            case DT_RELSZ:
            case DT_RELASZ:
                rel_size_ = dyns.d_val(i);
                break;
            case DT_RELENT:
            case DT_RELAENT:
                rel_entry_size_ = dyns.d_val(i);
                break;
            case DT_RELRSZ:
                relr_size_ = dyns.d_val(i);
                break;
            case DT_RELRENT:
                relr_entry_size_ = dyns.d_val(i);
                break;
            case DT_INIT:
                init_addr_ = dyns.d_val(i);
                break;
            case DT_FINI:
                fini_addr_ = dyns.d_val(i);
                break;
            default:
                break;
        }
    }
    if (rel_scnp_index != -1)
        get_relocationDyn_entries(rel_scnp_index, dynsym_scnp, dynstr_scnp);
    if (relr_scnp_index != -1)
        get_relocationRelr_entries(relr_scnp_index);
}

/* parse relative relocations for the section represented by DT_RELR in
 * the dynamic section. This section is encoded as RELR entries, which
 * decode to relocation addresses
 */
bool ObjectELF::get_relocationRelr_entries(unsigned relr_scnp_index) {
    Elf_X_Shdr *relr_scnp = getRegionHdrByIndex(relr_scnp_index);
    if (!relr_scnp) return false;

    Elf_X_Data relrdata = relr_scnp->get_data();
    if (!relrdata.isValid()) return false;

    unsigned char *ident = elfHdr ? elfHdr->e_ident() : NULL;
    if (!ident) return false;

    size_t entry_size = 0;
    if (ident[EI_CLASS] == ELFCLASS32)
        entry_size = sizeof(uint32_t);
    else if (ident[EI_CLASS] == ELFCLASS64)
        entry_size = sizeof(uint64_t);
    else
        return false;

    // DT_RELRENT must match the Elf{32,64}_Relr entry size, and DT_RELRSZ
    // must describe the byte size of the encoded RELR table
    if (relr_entry_size_ != entry_size) return false;
    if (relr_size_ != relrdata.d_size()) return false;
    if (relr_size_ % entry_size != 0) return false;

    size_t entry_count = relr_size_ / entry_size;
    if (entry_size == sizeof(uint32_t)) {
        relr_relocation_table_ =
            decodeRelrEntries(reinterpret_cast<uint32_t *>(relrdata.d_buf()),
                              entry_count);
    } else {
        relr_relocation_table_ =
            decodeRelrEntries(reinterpret_cast<uint64_t *>(relrdata.d_buf()),
                              entry_count);
    }

    return true;
}

/* parse relocations for the sections represented by DT_REL/DT_RELA in
 * the dynamic section. This section is the one we would want to emit
 */
bool ObjectELF::get_relocationDyn_entries(unsigned rel_scnp_index,
                                       Elf_X_Shdr *&dynsym_scnp,
                                       Elf_X_Shdr *&dynstr_scnp) {
    Elf_X_Data symdata = dynsym_scnp->get_data();
    Elf_X_Data strdata = dynstr_scnp->get_data();
    Elf_X_Shdr *rel_scnp = NULL;
    if (!symdata.isValid() || !strdata.isValid())
        return false;
    const char *strs = strdata.get_string();
    Elf_X_Sym sym = symdata.get_sym();

    unsigned num_rel_entries_found = 0;
    unsigned num_rel_entries = rel_size_ / rel_entry_size_;

    if (rel_addr_ + rel_size_ > rel_plt_addr_) {
        // REL/RELA section overlaps with REL PLT section
        num_rel_entries = (rel_plt_addr_ - rel_addr_) / rel_entry_size_;
    }
    while (num_rel_entries_found != num_rel_entries) {
        rel_scnp = getRegionHdrByIndex(rel_scnp_index++);
        Elf_X_Data reldata = rel_scnp->get_data();

        if (!reldata.isValid()) return false;
        Elf_X_Rel rel = reldata.get_rel();
        Elf_X_Rela rela = reldata.get_rela();

        if (sym.isValid() && (rel.isValid() || rela.isValid()) && strs) {
            /* Iterate over the entries. */
            for (uint32_t i = 0; i < (reldata.d_size() / rel_entry_size_); ++i) {
                num_rel_entries_found++;
                long offset;
                long addend;
                long index;
                unsigned long type;
                Region::RegionType rtype = Region::RT_REL;

                switch (reldata.d_type()) {
                    case ELF_T_REL:
                        offset = rel.r_offset(i);
                        addend = 0;
                        index = rel.R_SYM(i);
                        type = rel.R_TYPE(i);
                        break;

                    case ELF_T_RELA:
                        offset = rela.r_offset(i);
                        addend = rela.r_addend(i);
                        index = rela.R_SYM(i);
                        type = rela.R_TYPE(i);
                        rtype = Region::RT_RELA;
                        break;

                    default:
                        // We should never reach this case.
                        return false;
                };
                relocationEntry re(offset, string(&strs[sym.st_name(index)]), NULL, type);
                re.setAddend(addend);
                re.setRegionType(rtype);
                // The relocation names its symbol by index; several dynamic symbols can share
                // its name (foo@V1 and foo@@V2).  A relocation that names no symbol (index 0)
                // gets none.
                dyn_c_hash_map<std::string, std::vector<Symbol*>>::accessor a;
                if (index != 0 && symbols_.find(a, &strs[sym.st_name(index)])) {
                    vector<Symbol *> &syms = a->second;
                    for (auto s: syms) {
                        if (!s->isInDynSymtab() || s->getIndex() != static_cast<int>(index))
                            continue;
                        re.addDynSym(s);
                        break;
                    }
                }

                relocation_table_.push_back(re);
            }
        } else {
            return false;
        }

    }
    return true;
}

// The aarch64 PLT stubs of this object, keyed by the GOT slot each one jumps
// through.
//
// Striding over .plt the way the other architectures do cannot work here.  GNU
// ld sets sh_entsize to zero on aarch64 deliberately -- see binutils PR
// ld/26312 -- because .plt is not a table of fixed-size entries: a stub is 16
// bytes, or 24 built with BTI or with PAC-PLT, and the section also holds the
// header and may hold a TLSDESC stub.  Taking the size from the section header
// yields zero, and every relocation then lands on the address of the header.
//
// So read the stubs instead.  Whatever the variant, each one begins by loading
// the address it jumps to out of the GOT,
//
//     (bti c)
//     adrp x16, page of the slot
//     ldr  x17, [x16, #offset of the slot in that page]
//     ...
//
// and the slot it names is what a .rela.plt entry relocates, which is how a
// stub is matched to the symbol it stands for.  The header and the TLSDESC
// stub load through the GOT as well, but no .rela.plt entry names the slots
// they use, so they are left unmatched rather than having to be recognised.
static void aarch64_plt_stubs_by_got(const unsigned char *plt, Offset pltAddr,
                                     Offset pltSize,
                                     std::map<Offset, Offset> &stubByGot)
{
    // BTI C, the instruction a stub built for branch target identification
    // starts with, and where a call to such a stub lands.
    const uint32_t bti_c{0xd503245fu};

    for (Offset off = 0; off + 8 <= pltSize; off += 4)  {
        Offset pc{pltAddr + off};
        Offset slot{plt_stub_got_slot(plt + off, pltSize - off, pc, Dyninst::Arch_aarch64)};
        if (slot == Dyninst::ADDRESS_INVALID)  {
            continue;
        }

        Offset entry{pc};
        if (off >= 4)  {
            uint32_t prev{};
            Dyninst::read_memory_as(prev, plt + off - 4);
            if (prev == bti_c)  {
                entry = pc - 4;
            }
        }
        stubByGot[slot] = entry;
    }
}


bool ObjectELF::get_relocation_entries(Elf_X_Shdr *&rel_plt_scnp,
                                    Elf_X_Shdr *&dynsym_scnp,
                                    Elf_X_Shdr *&dynstr_scnp) {
    if (rel_plt_size_ && rel_plt_addr_) {
        Elf_X_Data reldata = rel_plt_scnp->get_data();
        Elf_X_Data symdata = dynsym_scnp->get_data();
        Elf_X_Data strdata = dynstr_scnp->get_data();

        if (reldata.isValid() && symdata.isValid() && strdata.isValid()) {
            Offset next_plt_entry_addr = plt_addr_;
            if (getArch() == Dyninst::Arch_x86 || getArch() == Dyninst::Arch_x86_64) {
                next_plt_entry_addr += plt_entry_size_;  // 1st PLT entry is special
            } else if (getArch() == Dyninst::Arch_ppc32) {
                bool extraStubs = false;

                // Sanity check.
                if (!plt_entry_size_) {
                    create_printf("%s[%d]:  FIXME:  plt_entry_size not established\n", FILE__, __LINE__);
                    plt_entry_size_ = 8;
                }

                if (plt_entry_size_ == 8) {
                    // Old style executable PLT section
                    next_plt_entry_addr += 9 * plt_entry_size_;  // 1st 9 PLT entries are special

                } else if (plt_entry_size_ == 16) {
                    // New style secure PLT
                    Region *plt = NULL, *dynamic = NULL,
                            *got = NULL, *glink = NULL;
                    unsigned int glink_addr = 0;
                    unsigned int stub_addr = 0;

                    // Find the GLINK section.  See ppc_elf_get_synthetic_symtab() in
                    // bfd/elf32-ppc.c of GNU's binutils for more information.

                    for (unsigned iter = 0; iter < regions_.size(); ++iter) {
                        std::string name = regions_[iter]->getRegionName();
                        if (name == PLT_NAME) plt = regions_[iter];
                        else if (name == DYNAMIC_NAME) dynamic = regions_[iter];
                        else if (name == GOT_NAME) got = regions_[iter];
                    }

                    // Rely on .dynamic section for prelinked binaries.
                    if (dynamic != NULL) {
                        Elf32_Dyn *dyn = (Elf32_Dyn *) dynamic->getPtrToRawData();
                        unsigned int count = dynamic->getMemSize() / sizeof(Elf32_Dyn);

                        for (unsigned int i = 0; i < count; ++i) {
                            // Use DT_LOPROC instead of DT_PPC_GOT to circumvent problems
                            // caused by early versions of libelf where DT_PPC_GOT has
                            // yet to be defined.
                            if (dyn[i].d_tag == DT_LOPROC) {
                                unsigned int g_o_t = dyn[i].d_un.d_val;
                                if (got != NULL) {
                                    unsigned char *data =
                                            (unsigned char *) got->getPtrToRawData();
                                    glink_addr = Dyninst::read_memory_as<unsigned int>
                                            (data + (g_o_t - got->getMemOffset() + 4));
                                    break;
                                }
                            }
                        }
                    }

                    // Otherwise, first entry in .plt section holds the glink address
                    if (glink_addr == 0) {
                        unsigned char *data = (unsigned char *) plt->getPtrToRawData();
                        glink_addr = Dyninst::read_memory_as<uint32_t>(data);
                    }

                    // Search for region that contains glink address
                    for (unsigned iter = 0; iter < regions_.size(); ++iter) {
                        unsigned int start = regions_[iter]->getMemOffset();
                        unsigned int end = start + regions_[iter]->getMemSize();
                        if (start <= glink_addr && glink_addr < end) {
                            glink = regions_[iter];
                            break;
                        }
                    }

                    if (!glink) {
                        return false;
                    }

                    // Find PLT function stubs.  They preceed the glink section.
                    stub_addr = glink_addr - (rel_plt_size_ / rel_plt_entry_size_) * 16;

                    const unsigned int LWZ_11_30 = 0x817e0000;
                    const unsigned int ADDIS_11_30 = 0x3d7e0000;
                    const unsigned int LWZ_11_11 = 0x816b0000;
                    const unsigned int MTCTR_11 = 0x7d6903a6;
                    const unsigned int BCTR = 0x4e800420;

                    unsigned char *sec_data = (unsigned char *) glink->getPtrToRawData();
                    auto insn = alignas_cast<unsigned int>
                            (sec_data + (stub_addr - glink->getMemOffset()));

                    // Keep moving pointer back if more -fPIC stubs are found.
                    while (sec_data < reinterpret_cast<decltype(sec_data)>(insn)) {
                        unsigned int *back = insn - 4;

                        if (((back[0] & 0xffff0000) == LWZ_11_30
                             && back[1] == MTCTR_11
                             && back[2] == BCTR)

                            || ((back[0] & 0xffff0000) == ADDIS_11_30
                                && (back[1] & 0xffff0000) == LWZ_11_11
                                && back[2] == MTCTR_11
                                && back[3] == BCTR)) {
                            extraStubs = true;
                            stub_addr -= 16;
                            insn = back;
                        } else {
                            break;
                        }
                    }

                    // Okay, this is where things get hairy.  If we have a one to one
                    // relationship between the glink stubs and plt entries (meaning
                    // extraStubs == false), then we can generate our relocationEntry
                    // objects normally below.

                    // However, if we have extra glink stubs, then we must generate
                    // relocations with unknown destinations for *all* stubs.  Then,
                    // we use the loop below to store additional information about
                    // the data plt entry keyed by plt entry address.

                    // Finally, if a symbol with any of the following forms:
                    //     [hex_addr].got2.plt_pic32.[sym_name]
                    //     [hex_addr].plt_pic32.[sym_name]
                    //
                    // matches the glink stub address, then stub symbols exist and we
                    // can rely on these tell us where the stub will eventually go.

                    if (extraStubs == true) {
                        std::string name;
                        relocationEntry re;

                        while (stub_addr < glink_addr) {
                            {
                            dyn_c_hash_map<Offset,std::vector<Symbol*>>::const_accessor ca;
                            if (symsByOffset_.find(ca, stub_addr)) {
                                name = ca->second[0]->getMangledName();
                                name = name.substr(name.rfind("plt_pic32.") + 10);
                            }
                            }

                            if (!name.empty()) {
                                re = relocationEntry(stub_addr, 0, name, NULL, 0);
                            } else {
                                re = relocationEntry(stub_addr, 0, "@plt", NULL, 0);
                            }
                            fbt_.push_back(re);
                            stub_addr += 16;
                        }

                        // Now prepare to iterate over plt below.
                        next_plt_entry_addr = plt_addr_;
                        plt_entry_size_ = 4;

                    } else {
                        next_plt_entry_addr = stub_addr;
                    }

                } else {
                    create_printf("ERROR: Can't handle %u PLT entry size\n",
                                  plt_entry_size_);
                    return false;
                }

                //  actually this is just fudged to make the offset value 72, which is what binutils uses
                //  Note that binutils makes the distinction between PLT_SLOT_SIZE (8),
                //  and PLT_ENTRY_SIZE (12).  PLT_SLOT_SIZE seems to be what we want, even though we also
                //  have PLT_INITIAL_ENTRY_SIZE (72)
                //  see binutils/bfd/elf32-ppc.c/h if more info is needed
                //next_plt_entry_addr += 72;  // 1st 6 PLT entries art special


            } else if (getArch() == Dyninst::Arch_ppc64) {
                // Unlike PPC32 Linux, we don't have a deterministic way of finding
                // PPC64 Linux linker stubs.  So, we'll wait until the CFG is built
                // inside Dyninst, and code read at that point.  To find them at this
                // point would require a scan of the entire .text section.
                //
                // If we're lucky, symbols may exist for these linker stubs.  They will
                // come in the following forms:
                //     [hex_addr].plt_call.[sym_name]
                //     [hex_addr].plt_branch.[sym_name]
                //     [hex_addr].long_branch.[sym_name]
                //     [hex_addr].plt_branch_r2off.[sym_name]
                //     [hex_addr].long_branch_r2off.[sym_name]
                //
                // Again unlike PPC32 above, we have no glink stub address to compare
                // against, so we must search through all symbols to find these names.
                //

                // First, map each .rela.plt relocation's symbol index to the GOT slot it
                // relocates.  The index, not the name, says which symbol: two versions of a
                // function (foo@V1 and foo@@V2) are both named "foo".
                std::unordered_map<long, Offset> plt_slot_by_index;

                // I'm not a fan of code duplication, but merging this into the
                // loop below would be ugly and difficult to maintain.
                Elf_X_Sym _sym = symdata.get_sym();
                Elf_X_Rel _rel = reldata.get_rel();
                Elf_X_Rela _rela = reldata.get_rela();
                const char *_strs = strdata.get_string();

                for (uint32_t i = 0; i < (rel_plt_size_ / rel_plt_entry_size_); ++i) {
                    long _offset;
                    long _index;

                    switch (reldata.d_type()) {
                        case ELF_T_REL:
                            _offset = _rel.r_offset(i);
                            _index = _rel.R_SYM(i);
                            break;

                        case ELF_T_RELA:
                            _offset = _rela.r_offset(i);
                            _index = _rela.R_SYM(i);
                            break;

                        default:
                            // We should never reach this case.
                            return false;
                    };

                    std::string _name = &_strs[_sym.st_name(_index)];
                    // I'm interested to see if this assert will ever fail.
                    if (!_name.length()) {
                        create_printf("Empty name for REL/RELA entry found, ignoring\n");
                        continue;
                    }

                    plt_slot_by_index[_index] = _offset;
                }
                // End code duplication.

                dyn_c_hash_map<std::string, std::vector<Symbol *> >::iterator iter;
                for (iter = symbols_.begin(); iter != symbols_.end(); ++iter) {
                    std::string name = iter->first;
                    if (name.length() > 8) {
                        if (name.substr(8, 10) == ".plt_call.")
                            name = name.substr(8 + 10);
                        else if (name.substr(8, 12) == ".plt_branch.")
                            name = name.substr(8 + 12);
                        else if (name.substr(8, 13) == ".long_branch.")
                            name = name.substr(8 + 13);
                        else if (name.substr(8, 18) == ".plt_branch_r2off.")
                            name = name.substr(8 + 18);
                        else if (name.substr(8, 19) == ".long_branch_r2off.")
                            name = name.substr(8 + 19);
                        else
                            continue;

                        // Remove possible trailing addend value.
                        std::string::size_type pos = name.rfind('+');
                        if (pos != std::string::npos) name.erase(pos);

                        // Split off the version (foo@V1, foo@@V2).
                        std::string version{};
                        pos = name.find('@');
                        if (pos != std::string::npos) {
                            std::string::size_type const ver_start{name.find_first_not_of('@', pos)};
                            if (ver_start != std::string::npos)
                                version = name.substr(ver_start);
                            name.erase(pos);
                        }

                        // Find the dynamic symbol this linker stub branches to: the one
                        // with this name and version.  Without a version in the stub's
                        // name, only a single dynamic symbol of this name will do.
                        Symbol *targ_sym = nullptr;
                        unsigned candidates{0};
                        {
                        dyn_c_hash_map<std::string,std::vector<Symbol*>>::const_accessor ca;
                        if (symbols_.find(ca, name))
                            for (Symbol *s : ca->second) {
                                if (!s->isInDynSymtab())
                                    continue;
                                if (!version.empty() &&
                                    (s->getVersions().empty() || s->getVersions().front() != version))
                                    continue;
                                targ_sym = s;
                                ++candidates;
                            }
                        }

                        // If a corresponding target symbol cannot be found for a
                        // named linker stub, then ignore it.  We'll find it during
                        // parsing.  None found, or several that the name cannot
                        // tell apart: no entry.
                        if (candidates != 1) {
                            create_printf("%s[%d]: linker stub %s: %u dynamic symbols "
                                          "match %s%s%s, no binding recorded\n",
                                          FILE__, __LINE__, iter->first.c_str(), candidates,
                                          name.c_str(), version.empty() ? "" : "@",
                                          version.c_str());
                            continue;
                        }

                        if (iter->second.size() != 1)
                            continue;
                        auto const slot = plt_slot_by_index.find(targ_sym->getIndex());
                        if (slot == plt_slot_by_index.end()) {
                            create_printf("%s[%d]: linker stub %s: no .rela.plt relocation "
                                          "for dynamic symbol %d, no binding recorded\n",
                                          FILE__, __LINE__, iter->first.c_str(),
                                          targ_sym->getIndex());
                            continue;
                        }

                        Symbol *stub_sym = iter->second[0];
                        relocationEntry re(stub_sym->getOffset(),
                                           slot->second,
                                           name,
                                           targ_sym);
                        fbt_.push_back(re);
                    }
                }

                // 1st plt entry is special.
                next_plt_entry_addr += plt_entry_size_;

            } else if (getArch() == Dyninst::Arch_aarch64) {
                next_plt_entry_addr += 2 * plt_entry_size_;
            } else if (getArch() == Dyninst::Arch_riscv64) {
                // The header is two entries in the ordinary PLT and three in
                // the Zicfilp one, and nothing in the section header says
                // which.  But .plt holds nothing else -- elfnn-riscv.c sizes it
                // as the header followed by one entry per relocation -- so
                // whatever is left once the entries are accounted for is the
                // header.
                Offset entries = 0;
                if (rel_plt_entry_size_)  {
                    entries = (Offset) plt_entry_size_ *
                              (rel_plt_size_ / rel_plt_entry_size_);
                }
                next_plt_entry_addr += (entries != 0 && plt_size_ > entries)
                                           ? plt_size_ - entries
                                           : 2 * plt_entry_size_;
            } else {
                next_plt_entry_addr += 4 * (plt_entry_size_); //1st 4 entries are special
            }


            Elf_X_Sym sym = symdata.get_sym();
            Elf_X_Rel rel = reldata.get_rel();
            Elf_X_Rela rela = reldata.get_rela();
            const char *strs = strdata.get_string();

            if (sym.isValid() && (rel.isValid() || rela.isValid()) && strs) {

                // Sometimes, PPC32 Linux may use this loop to update fbt entries.
                // Should stay -1 for all other platforms.  See notes above.
                int fbt_iter = -1;

                // On aarch64 a stub's address is read out of .plt rather than
                // counted off from the start of it.  See the comment on
                // aarch64_plt_stubs_by_got.
                std::map<Offset, Offset> plt_stub_by_got;
                if (getArch() == Dyninst::Arch_aarch64)  {
                    for (unsigned r = 0; r < regions_.size(); ++r)  {
                        if (regions_[r]->getRegionName() != PLT_NAME)  continue;
                        const unsigned char *plt =
                            reinterpret_cast<const unsigned char *>(regions_[r]->getPtrToRawData());
                        if (plt != NULL)  {
                            aarch64_plt_stubs_by_got(plt,
                                                     regions_[r]->getMemOffset(),
                                                     regions_[r]->getDiskSize(),
                                                     plt_stub_by_got);
                        }
                        break;
                    }
                }
                if (fbt_.size() > 0 && !fbt_[0].rel_addr() && fbt_[0].name() != "@plt")
                    fbt_iter = 0;

                for (uint32_t i = 0; i < (rel_plt_size_ / rel_plt_entry_size_); ++i) {
                    long offset;
                    long addend;
                    long index;
                    unsigned long type;
                    Region::RegionType rtype;

                    switch (reldata.d_type()) {
                        case ELF_T_REL:
                            offset = rel.r_offset(i);
                            addend = 0;
                            index = rel.R_SYM(i);
                            type = rel.R_TYPE(i);
                            rtype = Region::RT_REL;
                            break;

                        case ELF_T_RELA:
                            offset = rela.r_offset(i);
                            addend = rela.r_addend(i);
                            index = rela.R_SYM(i);
                            type = rela.R_TYPE(i);
                            rtype = Region::RT_RELA;
                            break;

                        default:
                            // We should never reach this case.
                            return false;
                    };

                    std::string targ_name = &strs[sym.st_name(index)];
                    vector<Symbol *> dynsym_list;
                    {
                    dyn_c_hash_map<std::string,std::vector<Symbol*>>::const_accessor ca;
                    if (symbols_.find(ca, targ_name)) {
                        const vector<Symbol *> &syms = ca->second;
			for (auto s: syms) {
                            if (!s->isInDynSymtab())
                                continue;
                            dynsym_list.push_back(s);
                        }
                    } else {
                        dynsym_list.clear();
                    }
                    }

                    // The relocation names its symbol by index.  Several dynamic symbols can share
                    // a name (two versions of a definition, foo@V1 and foo@@V2, at different
                    // addresses), so take the one at that index.  A relocation that names no
                    // symbol (index 0, such as IRELATIVE) gets none here; an IRELATIVE entry keeps
                    // the resolver it is given below.
                    Symbol *relSym{nullptr};
                    if (index != 0) {
                        for (Symbol *s : dynsym_list) {
                            if (s->getIndex() == static_cast<int>(index)) {
                                relSym = s;
                                break;
                            }
                        }
                    }

                    // Where the stub for this relocation is.  Everywhere but
                    // aarch64 that is the next entry in a fixed-size table.
                    Offset stub_addr = next_plt_entry_addr;
                    if (getArch() == Dyninst::Arch_aarch64)  {
                        auto sit =
                            plt_stub_by_got.find((Offset) offset);
                        if (sit == plt_stub_by_got.cend())  {
                            // Nothing in .plt jumps through this slot (a
                            // TLSDESC relocation, for one), so there is no stub
                            // to record.  A counted address would put the name
                            // on something that is not a stub, so the entry gets
                            // none.  It is still kept: the rewriter rebuilds
                            // .rela.plt from this table, and a relocation left
                            // out here is missing from the rewritten object.
                            // Symtab leaves such entries out of the binding
                            // table it hands to callers.
                            create_printf("%s[%d]: no PLT stub jumps through the "
                                          "slot relocated for %s\n",
                                          FILE__, __LINE__, targ_name.c_str());
                            stub_addr = 0;
                        }  else  {
                            stub_addr = sit->second;
                        }
                    }

                    if (fbt_iter == -1) { // Create new relocation entry.
                        relocationEntry re(stub_addr, offset, targ_name,
                                           NULL, type);
                        if (type == R_X86_64_IRELATIVE) {
                            vector<Symbol *> funcs;
                            dyn_c_hash_map<std::string, std::vector<Symbol *> >::iterator iter;
                            // find the resolver function and use that as the
                            // caller function symbol.  The resolver has not run
                            // so we don't know the ultimate destination.
                            // Since the funcsByOffset map hasn't been setup yet
                            // we cannot call associated_symtab->findFuncByEntryOffset
                            for (iter = symbols_.begin(); iter != symbols_.end(); ++iter) {
                                std::string name = iter->first;
                                Symbol *s = iter->second[0];
                                if (s->getOffset() == (Offset) addend) {
                                    // Use dynsym_list.push_back(sym) instead?
                                    re.addDynSym(s);
                                    break;
                                }
                            }
                        }
                        re.setAddend(addend);
                        re.setRegionType(rtype);
                        if (relSym != nullptr)
                            re.addDynSym(relSym);
                        fbt_.push_back(re);

                    } else { // Update existing relocation entry.
                        while ((unsigned) fbt_iter < fbt_.size() &&
                               fbt_[fbt_iter].name() == targ_name) {

                            fbt_[fbt_iter].setRelAddr(offset);
                            fbt_[fbt_iter].setAddend(addend);
                            fbt_[fbt_iter].setRegionType(rtype);
                            if (relSym != nullptr)
                                fbt_[fbt_iter].addDynSym(relSym);

                            ++fbt_iter;
                        }
                    }

                    next_plt_entry_addr += plt_entry_size_;
                }
                return true;
            }
        }
    }
    return false;
}

void ObjectELF::load_object(bool alloc_syms) {
    Elf_X_Shdr *bssscnp = 0;
    Elf_X_Shdr *symscnp = 0;
    Elf_X_Shdr *strscnp = 0;
    Offset txtaddr = 0;
    Offset dataddr = 0;
    Elf_X_Shdr *rel_plt_scnp = 0;
    Elf_X_Shdr *plt_scnp = 0;
    Elf_X_Shdr *got_scnp = 0;
    Elf_X_Shdr *dynsym_scnp = 0;
    Elf_X_Shdr *dynstr_scnp = 0;
    Elf_X_Shdr *dynamic_scnp = 0;
    Elf_X_Shdr *eh_frame_scnp = 0;
    Elf_X_Shdr *gcc_except = 0;
    Elf_X_Shdr *interp_scnp = 0;
    Elf_X_Shdr *opd_scnp = NULL;
    Elf_X_Shdr *symtab_shndx_scnp = NULL;

    { // binding contour (for "goto cleanup")

        // initialize "valid" regions of code and data segments
        code_vldS_ = (Offset) -1;
        code_vldE_ = 0;
        data_vldS_ = (Offset) -1;
        data_vldE_ = 0;

        // And attempt to parse the ELF data structures in the file....
        // EEL, added one more parameter

        if (!loaded_elf(txtaddr, dataddr, bssscnp, symscnp, strscnp,
                        rel_plt_scnp, plt_scnp, got_scnp, dynsym_scnp, dynstr_scnp,
                        dynamic_scnp, eh_frame_scnp, gcc_except, interp_scnp,
                        opd_scnp, symtab_shndx_scnp, true)) {
            goto cleanup;
        }

        addressWidth_nbytes = elfHdr->wordSize();

        // find code and data segments....
        find_code_and_data(*elfHdr, txtaddr, dataddr);

        get_valid_memory_areas(*elfHdr);

#if (defined(os_linux) || defined(os_freebsd))
        eh_frame_scn_ = eh_frame_scnp;
        if (eh_frame_scnp != 0 && gcc_except != 0) {
            find_catch_blocks(eh_frame_scnp, gcc_except,
                              txtaddr, dataddr, catch_addrs_);
        }

#endif
        if (interp_scnp) {
            interpreter_name_ = (char *) interp_scnp->get_data().d_buf();
        }

        // global symbols are put in global_symbols.
        // Experiment : lets try to be a bit more intelligent about
        // how we initially size the global_symbols table.
        // dictionary_lite takes an initial # of bins (2nd param),
        // a max bin load (3rd param), and a grow factor (4th param).
        // Leaving aside the grow factor, lets allocate an initial #
        // of bins = nsyms / max bin load.

#if defined(TIMED_PARSE)
        struct timeval starttime;
    gettimeofday(&starttime, NULL);
#endif
        if (alloc_syms) {
            // find symbol and string data
            Elf_X_Data symdata, strdata;

            if (symscnp && strscnp) {
                symdata = symscnp->get_data();
                strdata = strscnp->get_data();
                parse_symbols(symdata, strdata, bssscnp, symscnp, symtab_shndx_scnp, false);
            }

            no_of_symbols_ = nsymbols();

            // try to resolve the module names of global symbols
            // DWARF format (.debug_info section)
            fix_global_symbol_modules_static_dwarf();

            if (dynamic_addr_ && dynsym_scnp && dynstr_scnp) {
                symdata = dynsym_scnp->get_data();
                strdata = dynstr_scnp->get_data();
                parse_dynamicSymbols(dynamic_scnp, symdata, strdata, false);
            }



            //TODO
            //Have a hash on the symbol table. Iterate over dynamic symbol table to check if it exists
            //If yes set dynamic for the symbol ( How to distinguish between symbols only in symtab,
            //         symbols only in dynsymtab & symbols present in both).
            // Else add dynamic symbol to dictionary
            // (or) Have two sepearate dictionaries. Makes life easy!
            // Think about it today!!

#if defined(TIMED_PARSE)
            struct timeval endtime;
      gettimeofday(&endtime, NULL);
      unsigned long lstarttime = starttime.tv_sec * 1000 * 1000 + starttime.tv_usec;
      unsigned long lendtime = endtime.tv_sec * 1000 * 1000 + endtime.tv_usec;
      unsigned long difftime = lendtime - lstarttime;
      double dursecs = difftime/(1000);
      cout << "parsing/fixing/overriding elf took "<<dursecs <<" msecs" << endl;
#endif

            if (dynamic_addr_ && dynsym_scnp && dynstr_scnp) {
                parseDynamic(dynamic_scnp, dynsym_scnp, dynstr_scnp);
            }

            // populate "fbt_"
            if (rel_plt_scnp && dynsym_scnp && dynstr_scnp) {
                if (!get_relocation_entries(rel_plt_scnp, dynsym_scnp, dynstr_scnp)) {
                    goto cleanup;
                }
            }
            parse_all_relocations(dynsym_scnp, dynstr_scnp,
                                  symscnp, strscnp);

            handle_opd_relocations();
        }

        // Set rel type based on the ELF machine type
        relType_ = getRelTypeByElfMachine(elfHdr);

        if (opd_scnp) {
            parse_opd(opd_scnp);
        } else if (got_scnp) {
            // Add a single global TOC value...
        }

        if (elfHdr->e_machine() == EM_RISCV) {
            get_riscv_eflags();

            // From https://github.com/riscv-non-isa/riscv-elf-psabi-doc/blob/master/riscv-elf.adoc#attributes:
            // Attributes are encoded in a vendor-specific section of type
            // SHT_RISCV_ATTRIBUTES and name .riscv.attributes.

            // The attribute data contains a series of <tag, value> pair.
            // The tag is a uleb128 integer indication the attribute tag. The
            // value is the attribute value corresponding to the tag. The RISC-V
            // ABI defines that if the tag is even, the attribute value will be
            // an integer. Otherwise, it will be a string.

            // See https://github.com/bminor/binutils-gdb/blob/master/binutils/readelf.c
            size_t elf_len;
            const char *riscv_attr_addr = elfHdr->e_rawfile(elf_len) + riscv_attr_addr_;
            int riscv_attr_size = riscv_attr_size_;
            auto riscv_parse_attr_int = [this](int tag, int value) noexcept -> bool {
                switch (tag) {
                    case RiscvAttrTag::unaligned_access:
                        riscv_attrs.unaligned_access = boost::make_optional(value != 0);
                        return false;
                    case RiscvAttrTag::stack_align:
                        riscv_attrs.stack_align = boost::make_optional(value);
                        return false;
                    case RiscvAttrTag::priv_spec:
                        riscv_attrs.priv_spec = boost::make_optional(value);
                        return false;
                    case RiscvAttrTag::priv_spec_minor:
                        riscv_attrs.priv_spec_minor = boost::make_optional(value);
                        return false;
                    case RiscvAttrTag::priv_spec_revision:
                        riscv_attrs.priv_spec_revision = boost::make_optional(value);
                        return false;
                    case RiscvAttrTag::atomic_abi:
                        riscv_attrs.atomic_abi = boost::make_optional(value);
                        return false;
                    case RiscvAttrTag::x3_reg_usage:
                        riscv_attrs.x3_reg_usage = boost::make_optional(value);
                        return false;
                    default:
                        return true;
                }
            };
            auto riscv_parse_attr_string = [this](int tag, std::string value) noexcept -> bool {
                switch (tag) {
                    case RiscvAttrTag::arch:
                        riscv_attrs.riscv_extension_string = std::move(value);
                        return false;
                    default:
                        return true;
                }
            };
            bool result = parse_attrs(riscv_attr_addr,
                    riscv_attr_size,
                    "riscv",
                    riscv_parse_attr_int,
                    riscv_parse_attr_string);
            if (!result) {
                create_printf("%s[%d]: riscv attributes missing or corrupted\n", FILE__, __LINE__);
                return;
            }
            get_riscv_extensions();
        }

        return;
    } // end binding contour (for "goto cleanup2")

    cleanup:
    {
        /* NOTE: The file should NOT be munmap()ed.  The mapped file is
       used for function parsing (see dyninstAPI/src/symtab.C) */

        create_printf("%s[%d]:  failed to load elf object\n", FILE__, __LINE__);
    }
}

static Symbol::SymbolType pdelf_type(int elf_type, const string &name) {
    switch (elf_type) {
        case STT_FILE:
            return Symbol::ST_MODULE;
        case STT_SECTION:
            return Symbol::ST_SECTION;
        case STT_OBJECT:
            return Symbol::ST_OBJECT;
        case STT_TLS:
            return Symbol::ST_TLS;
        case STT_FUNC:
            if (Symbol::isColdClone(name))
                return Symbol::ST_CODE;
            else
                return Symbol::ST_FUNCTION;
        case STT_NOTYPE:
            return Symbol::ST_NOTYPE;
#if defined(STT_GNU_IFUNC)
        case STT_GNU_IFUNC:
            return Symbol::ST_INDIRECT;
#endif
        default:
            return Symbol::ST_UNKNOWN;
    }
}

static Symbol::SymbolLinkage pdelf_linkage(int elf_binding) {
    switch (elf_binding) {
        case STB_LOCAL:
            return Symbol::SL_LOCAL;
        case STB_WEAK:
            return Symbol::SL_WEAK;
        case STB_GLOBAL:
            return Symbol::SL_GLOBAL;
#if defined(STB_GNU_UNIQUE)
        case STB_GNU_UNIQUE:
            return Symbol::SL_UNIQUE;
#endif
    }
    return Symbol::SL_UNKNOWN;
}

static Symbol::SymbolVisibility pdelf_visibility(int elf_visibility) {
    switch (elf_visibility) {
        case STV_DEFAULT:
            return Symbol::SV_DEFAULT;
        case STV_INTERNAL:
            return Symbol::SV_INTERNAL;
        case STV_HIDDEN:
            return Symbol::SV_HIDDEN;
        case STV_PROTECTED:
            return Symbol::SV_PROTECTED;
    }
    return Symbol::SV_UNKNOWN;
}

//============================================================================

//linear search
bool lookUpSymbol(std::vector<Symbol *> &allsymbols, Offset &addr) {
    for (unsigned i = 0; i < allsymbols.size(); i++) {
        if (allsymbols[i]->getOffset() == addr) {
            return true;
        }
    }
    return false;
}

bool lookUpAddress(std::vector<Offset> &jumpTargets, Offset &addr) {
    for (unsigned i = 0; i < jumpTargets.size(); i++) {
        if (jumpTargets[i] == addr) {
            return true;
        }
    }
    return false;
}

//utitility function to print std::vector of symbols
void printSyms(std::vector<Symbol *> &allsymbols) {
    for (unsigned i = 0; i < allsymbols.size(); i++) {
        if (allsymbols[i]->getType() != Symbol::ST_FUNCTION) {
            continue;
        }
        cout << allsymbols[i] << endl;
    }
}

// Official Procedure Descriptor handler
//
// Some platforms (PPC64 Linux libc v2.1) only produce function
// symbols which point into the .opd section.  Find the actual
// function address in .text, and fix the symbol.
//
// Additionally, large binaries may contain multiple TOC values.
// Use the .opd section to determine the correct per-function TOC.
// See binutils' bfd/elf64-ppc.c for all the gory details.
//
// Symbol altering routines should be minimized to prevent problems
// in the rewrite case.  Instead, return a new symbol the encapsulates
// the correct information.

// In statically linked binaries, there are relocations against
// .opd section. We need to apply the relocations before using
// opd symbols.

void ObjectELF::parse_opd(Elf_X_Shdr *opd_hdr) {
    // If the OPD is filled in, parse it and fill in our TOC table
    if (!opd_hdr) return;

    Elf_X_Data data = opd_hdr->get_data();
    if (!(data.isValid())) return;

    // Let's read this puppy
    unsigned long *buf = (unsigned long *) data.d_buf();
    // In some cases, the OPD is a set of 3-tuples: <func offset, TOC, environment ptr>.
    // In others, it's a set of 2-tuples. Since we can't tell the difference, we
    // instead look for function offsets.
    // Heck, it can even change within the opd!

    // In almost all cases, the TOC is the same. So let's store it at the
    // special location 0 and only record differences.
    Offset baseTOC = buf[1];
    TOC_table_[0] = baseTOC;
    create_printf("Set base TOC to %p\n", (void*)baseTOC);

    // Note the lack of 32/64 here: okay because the only platform with an OPD
    // is 64-bit elf.
    unsigned i = 0;
    while (i < (data.d_size() / sizeof(unsigned long))) {
        Offset func = buf[i];
        Offset toc = buf[i + 1];

        if (func == 0 && i != 0) break;

        if (!symsByOffset_.contains(func)) {
            i++;
            continue;
        }

        if (toc != baseTOC) {
            TOC_table_[func] = toc;
            create_printf("Set TOC for %p to %p\n", (void*)func, (void*)toc);
        }
        i += 2;
    }
}

void ObjectELF::handle_opd_relocations() {

    unsigned int i = 0, opdregion = 0;
    while (i < regions_.size()) {
        if (regions_[i]->getRegionName().compare(".opd") == 0) {
            opdregion = i;
            break;
        }
        i++;
    }
    if (i == regions_.size()) return;

    vector<relocationEntry> region_rels = (regions_[opdregion])->getRelocations();
    vector<relocationEntry>::iterator rel_it;
    vector<Symbol *>::iterator sym_it;
    for (sym_it = opdsymbols_.begin(); sym_it != opdsymbols_.end(); ++sym_it) {
        for (rel_it = region_rels.begin(); rel_it != region_rels.end(); ++rel_it) {
            if ((*sym_it)->getPtrOffset() == (*rel_it).rel_addr()) {
                i = 0;
                while (i < regions_.size()) {
                    if (regions_[i]->getRegionName().compare((*rel_it).getDynSym()->getMangledName()) == 0) {
                        Region *targetRegion = regions_[i];
                        Offset regionOffset = targetRegion->getDiskOffset() + (*rel_it).addend();
                        (*sym_it)->setRegion(targetRegion);
                        (*sym_it)->setOffset(regionOffset);   // Store code address for the function.
                        break;
                    }
                    ++i;
                }
            }
        }
    }
    opdsymbols_.clear();
}

Symbol *ObjectELF::handle_opd_symbol(Region *opd, Symbol *sym) {
    if (!sym) return NULL;

    Offset soffset = sym->getOffset();
    if (!opd->isOffsetInRegion(soffset)) return NULL;  // Symbol must be in .opd section.

    Offset *opd_entry = (Offset *) opd->getPtrToRawData();
    opd_entry += (soffset - opd->getDiskOffset()) / sizeof(Offset); // table of offsets;
    Symbol *retval = new Symbol(*sym); // Copy the .opd symbol.
    retval->setOffset(opd_entry[0]);   // Store code address for the function.
    retval->setLocalTOC(opd_entry[1]); // Store TOC address for this function.
    retval->setPtrOffset(soffset);     // Original address is the ptr address.

    // Find the appropriate region for the new symbol.
    unsigned int i = 0;
    while (i < regions_.size()) {
        if (regions_[i]->isOffsetInRegion(opd_entry[0])) {
            retval->setRegion(regions_[i]);
            break;
        }
        ++i;
    }
    retval->setSymbolType(Symbol::ST_FUNCTION);
    return retval;
}

// parse_symbols(): populate "allsymbols"
bool ObjectELF::parse_symbols(Elf_X_Data &symdata, Elf_X_Data &strdata,
                           Elf_X_Shdr *bssscnp,
                           Elf_X_Shdr *symscnp,
                           Elf_X_Shdr *symtab_shndx_scnp,
                           bool /*shared*/) {
#if defined(TIMED_PARSE)
    struct timeval starttime;
  gettimeofday(&starttime, NULL);
#endif

    if (!symdata.isValid() || !strdata.isValid()) {
        return false;
    }

    Elf_X_Sym syms = symdata.get_sym();
    const char *strs = strdata.get_string();
    if (syms.isValid()) {
        std::vector<Symbol*> newsyms(syms.count());
        {
        #pragma omp for schedule(dynamic)
        for (unsigned i = 0; i < syms.count(); i++) {
            //If it is not a dynamic executable then we need undefined symbols
            //in symtab section so that we can resolve symbol references. So
            //we parse & store undefined symbols only if there is no dynamic
            //symbol table
            //1/09: not so anymore--we want to preserve all symbols,
            //regardless of file type

            int etype = syms.ST_TYPE(i);
            int ebinding = syms.ST_BIND(i);
            int evisibility = syms.ST_VISIBILITY(i);

            // resolve symbol elements
            string sname = &strs[syms.st_name(i)];
            Symbol::SymbolType stype = pdelf_type(etype, sname);
            Symbol::SymbolLinkage slinkage = pdelf_linkage(ebinding);
            Symbol::SymbolVisibility svisibility = pdelf_visibility(evisibility);
            unsigned ssize = syms.st_size(i);
            unsigned secNumber = syms.st_shndx(i);

            // Handle extended numbering
            if (secNumber == SHN_XINDEX && symtab_shndx_scnp != nullptr) {
                GElf_Sym symmem;
                Elf32_Word xndx;
                gelf_getsymshndx (symdata.elf_data(), symtab_shndx_scnp->get_data().elf_data(), i, &symmem, &xndx);
                secNumber = xndx;
            }

            Offset soffset;
            if (symscnp->isFromDebugFile()) {
                Offset soffset_dbg = syms.st_value(i);
                soffset = soffset_dbg;
                if (soffset_dbg) {
                    bool result;
                    result = convertDebugOffset(soffset_dbg, soffset);
                    if (!result) {
                        //Symbol does not match any section, can't convert
                        continue;
                    }
                }
            } else {
                soffset = syms.st_value(i);
            }

            /* icc BUG: Variables in BSS are categorized as ST_NOTYPE instead of
	 ST_OBJECT.  To fix this, we check if the symbol is in BSS and has
	 size > 0. If so, we can almost always say it is a variable and hence,
	 change the type from ST_NOTYPE to ST_OBJECT.
      */
            if (bssscnp) {
                Offset bssStart = Offset(bssscnp->sh_addr());
                Offset bssEnd = Offset(bssStart + bssscnp->sh_size());

                if ((bssStart <= soffset) && (soffset < bssEnd) && (ssize > 0) &&
                    (stype == Symbol::ST_NOTYPE)) {
                    stype = Symbol::ST_OBJECT;
                }
            }

            // discard "dummy" symbol at beginning of file
            if (i == 0 && sname == "" && soffset == (Offset) 0)
                continue;


            Region *sec;
	    // SecNumber 0 is a NULL section, representing undef symbols
            if (secNumber >= 1 && secNumber < regions_.size()) {
                sec = regions_[secNumber];
            } else {
                sec = NULL;
            }
            int ind = int(i);
            int strindex = syms.st_name(i);

            if (stype == Symbol::ST_SECTION && sec != NULL) {
                sname = sec->getRegionName();
                soffset = sec->getDiskOffset();
            }

            Symbol *newsym = new Symbol(sname,
                                        stype,
                                        slinkage,
                                        svisibility,
                                        soffset,
                                        NULL,
                                        sec,
                                        ssize,
                                        false,
                                        (secNumber == SHN_ABS),
                                        ind,
                                        strindex,
                                        (secNumber == SHN_COMMON));
            newsyms[i] = newsym;

            if (stype == Symbol::ST_UNKNOWN)
                newsym->setInternalType(etype);
            newsym->setElfOther(syms.st_other(i));

            if (sec && sec->getRegionName() == OPD_NAME && stype == Symbol::ST_FUNCTION) {
                newsym = handle_opd_symbol(sec, newsym);
                #pragma omp critical
                opdsymbols_.push_back(newsym);
            }
            {
            dyn_c_hash_map<std::string,std::vector<Symbol*>>::accessor a;
            if(!symbols_.insert(a, {sname, {newsym}}))
                a->second.push_back(newsym);
            }
            {
            dyn_c_hash_map<Offset,std::vector<Symbol*>>::accessor a2;
            if(!symsByOffset_.insert(a2, {newsym->getOffset(), {newsym}}))
                a2->second.push_back(newsym);
            }
        }
        }
    }
#if defined(TIMED_PARSE)
    struct timeval endtime;
  gettimeofday(&endtime, NULL);
  unsigned long lstarttime = starttime.tv_sec * 1000 * 1000 + starttime.tv_usec;
  unsigned long lendtime = endtime.tv_sec * 1000 * 1000 + endtime.tv_usec;
  unsigned long difftime = lendtime - lstarttime;
  double dursecs = difftime/(1000 * 1000);
  cout << "parsing elf took "<<dursecs <<" secs" << endl;
#endif
    return true;
}

// parse_symbols(): populate "allsymbols"
// Lazy parsing of dynamic symbol  & string tables
// Parsing the dynamic symbols lazily would certainly
// not increase the overhead of the entire parse
void ObjectELF::parse_dynamicSymbols(Elf_X_Shdr *&
dyn_scnp, Elf_X_Data &symdata,
                                  Elf_X_Data &strdata,
                                  bool /*shared*/) {
#if defined(TIMED_PARSE)
    struct timeval starttime;
  gettimeofday(&starttime, NULL);
#endif

    Elf_X_Sym syms = symdata.get_sym();
    const char *strs = strdata.get_string();
    Elf_X_Shdr *versymSec = NULL, *verneedSec = NULL, *verdefSec = NULL;
    Elf_X_Data data = dyn_scnp->get_data();
    Elf_X_Dyn dyns = data.get_dyn();
    unsigned verneednum = 0, verdefnum = 0;
    Elf_X_Versym symVersions;
    Elf_X_Verdef *symVersionDefs = NULL;
    Elf_X_Verneed *symVersionNeeds = NULL;
    for (unsigned i = 0; i < dyns.count(); ++i) {
        switch (dyns.d_tag(i)) {
            case DT_NEEDED:
                if(strs) deps_.push_back(&strs[dyns.d_ptr(i)]);
                break;
            case DT_VERSYM:
                versymSec = getRegionHdrByAddr(dyns.d_ptr(i));
                break;
            case DT_VERNEED:
                verneedSec = getRegionHdrByAddr(dyns.d_ptr(i));
                break;
            case DT_VERDEF:
                verdefSec = getRegionHdrByAddr(dyns.d_ptr(i));
                break;
            case DT_VERNEEDNUM:
                verneednum = dyns.d_ptr(i);
                break;
            case DT_VERDEFNUM:
                verdefnum = dyns.d_ptr(i);
                break;
            case DT_SONAME:
                if(strs) soname_ = &strs[dyns.d_ptr(i)];
            default:
                break;
        }
    }
    if (versymSec)
        symVersions = versymSec->get_data().get_versyms();
    if (verdefSec)
        symVersionDefs = verdefSec->get_data().get_verDefSym();
    if (verneedSec)
        symVersionNeeds = verneedSec->get_data().get_verNeedSym();

    for (unsigned i = 0; i < verdefnum; i++) {
        Elf_X_Verdaux *aux = symVersionDefs->get_aux();
        for(unsigned j=0; j< symVersionDefs->vd_cnt(); j++){
            if(strs) versionMapping[symVersionDefs->vd_ndx()].push_back(&strs[aux->vda_name()]);
            Elf_X_Verdaux *auxnext = aux->get_next();
            delete aux;
            aux = auxnext;
        }
        Elf_X_Verdef *symVersionDefsnext = symVersionDefs->get_next();
        delete symVersionDefs;
        symVersionDefs = symVersionDefsnext;
    }

    for (unsigned i = 0; i < verneednum; i++) {
        Elf_X_Vernaux *aux = symVersionNeeds->get_aux();
        for(unsigned j=0; j< symVersionNeeds->vn_cnt(); j++){
            if(strs) versionMapping[aux->vna_other()].push_back(&strs[aux->vna_name()]);
            if(strs) versionFileNameMapping[aux->vna_other()] = &strs[symVersionNeeds->vn_file()];
            Elf_X_Vernaux *auxnext = aux->get_next();
            delete aux;
            aux = auxnext;
        }
        Elf_X_Verneed *symVersionNeedsnext = symVersionNeeds->get_next();
        delete symVersionNeeds;
        symVersionNeeds = symVersionNeedsnext;
    }
    if(!strs) return;
    if(syms.isValid()) {
        for (unsigned i = 0; i < syms.count(); i++) {
            int etype = syms.ST_TYPE(i);
            int ebinding = syms.ST_BIND(i);
            int evisibility = syms.ST_VISIBILITY(i);

            // resolve symbol elements
            string sname = &strs[syms.st_name(i)];
            Symbol::SymbolType stype = pdelf_type(etype, sname);
            Symbol::SymbolLinkage slinkage = pdelf_linkage(ebinding);
            Symbol::SymbolVisibility svisibility = pdelf_visibility(evisibility);
            unsigned ssize = syms.st_size(i);
            Offset soffset = syms.st_value(i);
            unsigned secNumber = syms.st_shndx(i);

            // discard "dummy" symbol at beginning of file
            if (i == 0 && sname == "" && soffset == 0)
                continue;

            Region *sec;
            if (secNumber >= 1 && secNumber < regions_.size()) {
                sec = regions_[secNumber];
            } else {
                sec = NULL;
            }

            int ind = int(i);
            int strindex = syms.st_name(i);

            Symbol *newsym = new Symbol(sname,
                                        stype,
                                        slinkage,
                                        svisibility,
                                        soffset,
                                        NULL,
                                        sec,
                                        ssize,
                                        true,  // is dynamic
                                        (secNumber == SHN_ABS),
                                        ind,
                                        strindex,
                                        (secNumber == SHN_COMMON));

            if (stype == Symbol::ST_UNKNOWN)
                newsym->setInternalType(etype);
            newsym->setElfOther(syms.st_other(i));

            if (versymSec) {
                unsigned short raw = symVersions.get(i);
                bool hidden = raw >> 15;
                int index = raw & 0x7fff;
                if (versionFileNameMapping.find(index) != versionFileNameMapping.end()) {
                    newsym->setVersionFileName(versionFileNameMapping[index]);
                }
                if (versionMapping.find(index) != versionMapping.end()) {
                    newsym->setVersions(versionMapping[index]);
                }
                if (hidden) {
                    newsym->setVersionHidden();
                }
            }
            // register symbol in dictionary

            if (sec && sec->getRegionName() == OPD_NAME && stype == Symbol::ST_FUNCTION) {
                newsym = handle_opd_symbol(sec, newsym);
                opdsymbols_.push_back(newsym);
            }
            {
            dyn_c_hash_map<std::string,std::vector<Symbol*>>::accessor a;
            if(!symbols_.insert(a, {sname, {newsym}}))
                a->second.push_back(newsym);
            }
            {
            dyn_c_hash_map<Offset,std::vector<Symbol*>>::accessor a2;
            if(!symsByOffset_.insert(a2, {newsym->getOffset(), {newsym}}))
                a2->second.push_back(newsym);
            }
        }
    }

#if defined(TIMED_PARSE)
    struct timeval endtime;
  gettimeofday(&endtime, NULL);
  unsigned long lstarttime = starttime.tv_sec * 1000 * 1000 + starttime.tv_usec;
  unsigned long lendtime = endtime.tv_sec * 1000 * 1000 + endtime.tv_usec;
  unsigned long difftime = lendtime - lstarttime;
  double dursecs = difftime/(1000 * 1000);
  cout << "parsing elf took "<<dursecs <<" secs" << endl;
#endif
}

/********************************************************
 *
 * For object files only....
 *   read the .debug_info section to find the module of global symbols
 *   see documents...
 *   - "DWARF Debugging Information Format"
 *   - "A Consumer Libary Interface to DWARF"
 *
 ********************************************************/

bool ObjectELF::fix_global_symbol_modules_static_dwarf() {
    /* Initialize libdwarf. */
    Dwarf **dbg_ptr = dwarf->type_dbg();
    if (!dbg_ptr) return false;

    dwarf_printf("At fix_global_symbol_modules_static_dwarf\n");
    Dwarf *dbg = *dbg_ptr;

    std::vector<Dwarf_Die> dies;
    size_t cu_header_size;
    for (Dwarf_Off cu_off = 0, next_cu_off;
         dwarf_nextcu(dbg, cu_off, &next_cu_off, &cu_header_size,
                      NULL, NULL, NULL) == 0;
         cu_off = next_cu_off)
    {
        Dwarf_Off cu_die_off = cu_off + cu_header_size;
        Dwarf_Die cu_die, *cu_die_p;
        cu_die_p = dwarf_offdie(dbg, cu_die_off, &cu_die);

        // As of DWARF 5, only full and partial CUs contain debug info for symbols
        bool const is_partialcu = DwarfDyninst::is_partial_unit(cu_die);
        bool const is_fullcu = DwarfDyninst::is_full_unit(cu_die);
        if (!(is_partialcu || is_fullcu)) {
            continue;
        }

        if (cu_die_p == NULL) continue;
        //if(dies_seen.find(cu_die_off) != dies_seen.end()) continue;

        dies.push_back(cu_die);
    }
    dwarf_printf("Number of CU DIEs seen %zu\n", dies.size());

    /* Iterate over the compilation-unit headers. */
    for (size_t i = 0; i < dies.size(); i++) {
        Dwarf_Die cu_die = dies[i];

        std::string modname = DwarfDyninst::cu_name(cu_die);

        auto const loc = dwarf_dieoffset(&cu_die);

        dwarf_printf("Locating ranges for module '%s' at offset 0x%zx\n", modname.c_str(), loc);
        std::vector<AddressRange> mod_ranges = DwarfWalker::getDieRanges(cu_die);
        auto *m = associated_symtab->findModuleByOffset(loc);
        if(!m) {
          m = new SymtabAPI::Module(lang_Unknown, loc, modname, associated_symtab);
        }
        dwarf_printf("Adding %zu ranges to '%s'\n", mod_ranges.size(), m->fileName().c_str());
        for (auto r = mod_ranges.begin(); r != mod_ranges.end(); ++r)
        {
            m->addRange(r->first, r->second);
        }
        if (!m->hasRanges())
        {
            dwarf_printf("No ranges found. Checking source lines\n");
            Dwarf_Lines *lines;
            size_t num_lines;
            if (dwarf_getsrclines(&cu_die, &lines, &num_lines) == 0)
            {
                Dwarf_Addr low;
                for (size_t j = 0; j < num_lines; ++j) {
                    Dwarf_Line *line = dwarf_onesrcline(lines, j);
                    if ((dwarf_lineaddr(line, &low) == 0) && low)
                    {
                        Dwarf_Addr high = low;
                        int result = 0;
                        for (; (j < num_lines) &&
                               (result == 0); ++j)
                        {
                            line = dwarf_onesrcline(lines, j);
                            if (!line) continue;

                            bool is_end = false;
                            result = dwarf_lineendsequence(line, &is_end);
                            if (result == 0 && is_end) {
                                result = dwarf_lineaddr(line, &high);
                                break;
                            }

                        }
                        m->addRange(low, high);
                    }
                }
            }
        }
        DwarfWalker::buildSrcFiles(dbg, cu_die, m->getStrings());
        // dies_seen.insert(cu_die_off);

        // 'addModule' finalizes the Module's ranges, so do not add until after they are computed
        associated_symtab->addModule(m);
    }

    return true;
}

// find_code_and_data(): populates the following members:
//   code_ptr_, code_off_, code_len_
//   data_ptr_, data_off_, data_len_
void ObjectELF::find_code_and_data(Elf_X &elf,
                                Offset txtaddr,
                                Offset dataddr) {
    /* Note:
   * .o's don't have program headers, so these fields are populated earlier
   * when the sections are processed -> see loaded_elf()
   */

    for (auto i = 0UL; i < elf.e_phnum(); ++i) {
        Elf_X_Phdr &phdr = elf.get_phdr(i);

        char *file_ptr = (char *) mf->base_addr();
        // The code pointer, offset, & length should be set even if
        // txtaddr=0, so in this case we set these values by
        // identifying the segment that contains the entryAddress
        if (((phdr.p_vaddr() <= txtaddr) &&
             (phdr.p_vaddr() + phdr.p_filesz() > txtaddr)) ||
            (!txtaddr && ((phdr.p_vaddr() <= entryAddress_) &&
                          (phdr.p_vaddr() + phdr.p_filesz() > entryAddress_)))) {

            if (code_ptr_ == 0 && code_off_ == 0 && code_len_ == 0) {
                code_ptr_ = (char *) (void *) &file_ptr[phdr.p_offset()];
                code_off_ = (Offset) phdr.p_vaddr();
                code_len_ = (unsigned) phdr.p_filesz();
            }

        } else if (((phdr.p_vaddr() <= dataddr) &&
                    (phdr.p_vaddr() + phdr.p_filesz() > dataddr)) ||
                   (!dataddr && (phdr.p_type() == PT_LOAD))) {
            if (data_ptr_ == 0 && data_off_ == 0 && data_len_ == 0) {
                data_ptr_ = (char *) (void *) &file_ptr[phdr.p_offset()];
                data_off_ = (Offset) phdr.p_vaddr();
                data_len_ = (unsigned) phdr.p_filesz();
            }
        }
    }
}

ObjectELF::ObjectELF(MappedFile *mf_, bool, void (*err_func)(const char *),
                     bool alloc_syms, Symtab *st) :
        Object(mf_, err_func, st),
        elfHdr(NULL),
        hasReldyn_(false),
        hasReladyn_(false),
        hasRelrdyn_(false),
        hasRelplt_(false),
        hasRelaplt_(false),
        relType_(Region::RT_REL),
        hasNoteSection_(false),
        elf_hash_addr_(0), gnu_hash_addr_(0),
        dynamic_offset_(0), dynamic_size_(0), dynsym_size_(0),
        init_addr_(0), fini_addr_(0),
        text_addr_(0), text_size_(0),
        symtab_addr_(0), strtab_addr_(0),
        dynamic_addr_(0), dynsym_addr_(0), dynstr_addr_(0),
        got_addr_(0), got_size_(0),
        plt_addr_(0), plt_size_(0), plt_entry_size_(0),
        rel_plt_addr_(0), rel_plt_size_(0), rel_plt_entry_size_(0),
        rel_addr_(0), rel_size_(0), rel_entry_size_(0),
        relr_addr_(0), relr_size_(0), relr_entry_size_(0),
        opd_addr_(0), opd_size_(0),
        dwarvenDebugInfo(false),
        loadAddress_(0), entryAddress_(0),
        interpreter_name_(NULL),
        hasPieFlag_(false),
        hasDtDebug_(false),
        hasProgramLoad_(false),
        hasBitsAlloc_(false),
        hasDebugSections_(false),
        hasModinfo_(false),
        hasGnuLinkonceThisModule_(false),
        isStripped(false),
        dwarf(NULL),
        EEL(false), did_open(false),
        obj_type_(ObjectType::Unknown),
        DbgSectionMapSorted(false),
        soname_(NULL),
        containingFunc(nullptr)
{
    li_for_object = NULL; 
    file_format_ = FileFormat::ELF;
#if defined(TIMED_PARSE)
    struct timeval starttime;
  gettimeofday(&starttime, NULL);
#endif

    if (mf->base_addr() == NULL) {
        elfHdr = Elf_X::newElf_X(mf->getFD(), ELF_C_READ, NULL, mf_->filename());
    } else {
        elfHdr = Elf_X::newElf_X((char *) mf->base_addr(), mf->size(), mf_->filename());
    }

    // ELF header: sanity check
    if (!elfHdr->isValid()) {
        log_elferror(err_func_, "ELF header");
        has_error = true;
        return;
    } else if (!pdelf_check_ehdr(*elfHdr)) {
        log_elferror(err_func_, "ELF header failed integrity check");
        has_error = true;
        return;
    }

    dwarf = DwarfHandle::createDwarfHandle(mf_->filename(), elfHdr);

    if (elfHdr->e_type() == ET_DYN) {
        load_object(alloc_syms);
    } else if (elfHdr->e_type() == ET_REL || elfHdr->e_type() == ET_EXEC) {
        load_object(alloc_syms);
    } else {
        log_perror(err_func_, "Invalid filetype in Elf header");
        has_error = true;
        return;
    }

    // if this object can only be an executable, then say it is an executable
    // and not a shared library.  This means that libraries that also
    // executables are treated as shared libraries.
    is_aout_ = isOnlyExecutable();

#if defined(TIMED_PARSE)
    struct timeval endtime;
  gettimeofday(&endtime, NULL);
  unsigned long lstarttime = starttime.tv_sec * 1000 * 1000 + starttime.tv_usec;
  unsigned long lendtime = endtime.tv_sec * 1000 * 1000 + endtime.tv_usec;
  unsigned long difftime = lendtime - lstarttime;
  double dursecs = difftime/(1000 );
  cout << "obj parsing in Object-elf took "<<dursecs <<" msecs" << endl;
#endif
}

ObjectELF::~ObjectELF() {
    relocation_table_.clear();
    fbt_.clear();
    allRegionHdrs.clear();
    versionMapping.clear();
    versionFileNameMapping.clear();
    deps_.clear();
    if (li_for_object) {
        delete li_for_object;
        li_for_object = NULL;
    }
}

void ObjectELF::log_elferror(void (*err_func)(const char *), const char *msg) {
    const char *err = elf_errmsg(elf_errno());
    err = err ? err : "(bad elf error)";
    string str = string(err) + string(msg);
    err_func(str.c_str());
}

bool ObjectELF::get_func_binding_table(std::vector<relocationEntry> &fbt) const {
    if (!plt_addr_ || (!fbt_.size())) return false;
    fbt = fbt_;
    return true;
}

bool ObjectELF::get_func_binding_table_ptr(const std::vector<relocationEntry> *&fbt) const {
    if (!plt_addr_ || (!fbt_.size())) return false;
    fbt = &fbt_;
    return true;
}

void ObjectELF::getDependencies(std::vector<std::string> &deps) {
    deps = deps_;
}

bool ObjectELF::addRelocationEntry(relocationEntry &re) {
    relocation_table_.push_back(re);
    return true;
}

#ifdef DEBUG

// stream-based debug output
const ostream &ObjectELF::dump_state_info(ostream &s)
{
  s << "Debugging Information for Object (address) : " << this << endl;

  s << " <<begin debugging info for base object>>" << endl;
  ObjectELF::dump_state_info(s);
  s << " <<end debuggingo info for base object>>" << endl;

  s << " dynsym_addr_ = " << dynsym_addr_ << endl;
  s << " dynstr_addr_ = " << dynstr_addr_ << endl;
  s << " got_addr_ = " << got_addr_ << endl;
  s << " plt_addr_ = " << plt_addr_ << endl;
  s << " plt_size_ = " << plt_size_ << endl;
  s << " plt_entry_size_ = " << plt_entry_size_ << endl;
  s << " rel_plt_addr_ = " << rel_plt_addr_ << endl;
  s << " rel_plt_size_ = " << rel_plt_size_ << endl;
  s << " rel_plt_entry_size_ = " << rel_plt_entry_size_ << endl;
  s << " rel_size_ = " << rel_size_ << endl;
  s << " rel_entry_size_ = " << rel_entry_size_ << endl;
  s << " relr_addr_ = " << relr_addr_ << endl;
  s << " relr_size_ = " << relr_size_ << endl;
  s << " relr_entry_size_ = " << relr_entry_size_ << endl;
  s << " dwarvenDebugInfo = " << dwarvenDebugInfo << endl;

  // and dump the relocation table....
  s << " fbt_ = (field seperator :: )" << endl;
  for (unsigned i=0; i < fbt_.size(); i++) {
    s << fbt_[i] << " :: ";
  }
  s << endl;

  return s;
}

#endif


Offset ObjectELF::getPltSlot(string funcName) const {
    relocationEntry re;
    Offset offset = 0;

    for (unsigned int i = 0; i < fbt_.size(); i++) {
        if (funcName == fbt_[i].name()) {
            offset = fbt_[i].rel_addr();
        }
    }

    return offset;
}

//
// get_valid_memory_areas - get ranges of code/data segments that have
//                       sections mapped to them
//

void ObjectELF::get_valid_memory_areas(Elf_X &elf) {
    for (unsigned i = 0; i < elf.e_shnum(); ++i) {
        Elf_X_Shdr &shdr = elf.get_shdr(i);
        if (!shdr.isValid()) {
            break;
        }
        if (shdr.sh_flags() & SHF_ALLOC) { // This section is in memory
            if (code_off_ <= shdr.sh_addr() &&
                shdr.sh_addr() <= code_off_ + code_len_) {
                if (shdr.sh_addr() < code_vldS_)
                    code_vldS_ = shdr.sh_addr();
                if (shdr.sh_addr() + shdr.sh_size() > code_vldE_)
                    code_vldE_ = shdr.sh_addr() + shdr.sh_size();

            } else if (data_off_ <= shdr.sh_addr() &&
                       shdr.sh_addr() <= data_off_ + data_len_) {
                if (shdr.sh_addr() < data_vldS_)
                    data_vldS_ = shdr.sh_addr();
                if (shdr.sh_addr() + shdr.sh_size() > data_vldE_)
                    data_vldE_ = shdr.sh_addr() + shdr.sh_size();
            }
        }
    }
}


#if (defined(os_linux) || defined(os_freebsd))

static unsigned long read_uleb128(const unsigned char *data, unsigned *bytes_read) {
    unsigned long result = 0;
    unsigned shift = 0;
    *bytes_read = 0;
    while (1) {
        result |= (data[*bytes_read] & 0x7f) << shift;
        if ((data[(*bytes_read)++] & 0x80) == 0)
            break;
        shift += 7;
    }
    return result;
}

static signed long read_sleb128(const unsigned char *data, unsigned *bytes_read) {
    unsigned long result = 0;
    unsigned shift = 0;
    *bytes_read = 0;
    while (1) {
        result |= (data[*bytes_read] & 0x7f) << shift;
        shift += 7;
        if ((data[*bytes_read] & 0x80) == 0)
            break;
        (*bytes_read)++;
    }
    if (shift < sizeof(int) && (data[*bytes_read] & 0x40))
        result |= -(1 << shift);
    (*bytes_read)++;

    return result;
}

static uint16_t endian_16bit(const uint16_t value, bool big) {
    if (big) return be16toh(value);
    else return le16toh(value);
}
static uint32_t endian_32bit(const uint32_t value, bool big) {
    if (big) return be32toh(value);
    else return le32toh(value);
}
static uint64_t endian_64bit(const uint64_t value, bool big) {
    if (big) return be64toh(value);
    else return le64toh(value);
}

static int read_val_of_type(int type, unsigned long *value, const unsigned char *addr,
                            const mach_relative_info &mi) {
    unsigned size = 0;
    if (type == DW_EH_PE_omit)
        return 0;

    unsigned long base = 0x0;
    /**
   * LSB Standard says that the upper four bits (0xf0) encode the base.
   * Except that none of these values should their upper bits set,
   * and I'm finding the upper bit seems to sometimes contain garbage.
   * gcc uses the 0x70 bits in its exception parsing, so that's what we'll do.
   **/
    switch (type & 0x70) {
        case DW_EH_PE_pcrel:
            base = mi.pc;
            break;
        case DW_EH_PE_textrel:
            base = mi.text;
            break;
        case DW_EH_PE_datarel:
            base = mi.data;
            break;
        case DW_EH_PE_funcrel:
            base = mi.func;
            break;
    }

    if ((type & 0x70) == DW_EH_PE_aligned) {
        if (mi.word_size == 4) {
            addr = (const unsigned char *) (((unsigned long) addr + 3) & (~0x3l));
        } else if (mi.word_size == 8) {
            addr = (const unsigned char *) (((unsigned long) addr + 7) & (~0x7l));
        }
    }


    switch (type & 0x0f) {
        case DW_EH_PE_absptr:
            if (mi.word_size == 4) {
                *value = (unsigned long) endian_32bit(Dyninst::read_memory_as<uint32_t>(addr), mi.big_input);
                size = 4;
            } else if (mi.word_size == 8) {
                *value = (unsigned long) endian_64bit(Dyninst::read_memory_as<uint64_t>(addr), mi.big_input);
                size = 8;
            }
            break;
        case DW_EH_PE_uleb128:
            *value = read_uleb128(addr, &size);
            break;
        case DW_EH_PE_sleb128:
            *value = read_sleb128(addr, &size);
            break;
        case DW_EH_PE_udata2:
            *value = endian_16bit(Dyninst::read_memory_as<uint16_t>(addr), mi.big_input);
            size = 2;
            break;
        case DW_EH_PE_sdata2:
            *value = endian_16bit(Dyninst::read_memory_as<uint16_t>(addr), mi.big_input);
            size = 2;
            break;
        case DW_EH_PE_udata4:
            *value = endian_32bit(Dyninst::read_memory_as<uint32_t>(addr), mi.big_input);
            size = 4;
            break;
        case DW_EH_PE_sdata4:
            *value = endian_32bit(Dyninst::read_memory_as<uint32_t>(addr), mi.big_input);
            size = 4;
            break;
        case DW_EH_PE_udata8:
            *value = endian_64bit(Dyninst::read_memory_as<uint64_t>(addr), mi.big_input);
            size = 8;
            break;
        case DW_EH_PE_sdata8:
            *value = endian_64bit(Dyninst::read_memory_as<uint64_t>(addr), mi.big_input);
            size = 8;
            break;
        default:
            fprintf(stderr, "Unhandled type %d\n", type & 0x0f);
            return -1;
    }

    if (*value) {
        *value += base;
        // The addition of the base can lead to arithemtic overflow.
        // We need to adjust the final value based on its size.
        if (size == 2) {
            *value = (*value) & 0xFFFF;
        } else if (size == 4) {
            *value = (*value) & 0xFFFFFFFF;
        }
        if (type & DW_EH_PE_indirect) {
            // When there is a indirect catch block,
            // it is often the case that the indirect pointer would point
            // to a dynamic section, not resolvable at static time.
            // We currently ignore this dynamic catch block.
            *value = 0;
        }
    }
    return size;
}


/**
 * On GCC 3.x/x86 we find catch blocks as follows:
 *   1. We start with a list of FDE entries in the .eh_frame
 *      table.
 *   2. Each FDE entry has a pointer to a  CIE entry.  The CIE
 *      tells us whether the FDE has any 'Augmentations', and
 *      the types of those augmentations.  The FDE also
 *      contains a pointer to a function.
 *   3. If one of the FDE augmentations is a 'Language Specific Data Area'
 *      then we have a pointer to one or more entires in the gcc_except_table.
 *   4. The gcc_except_table contains entries that point
 *      to try and catch blocks, all encoded as offsets
 *      from the function start (it doesn't tell you which
 *      function, however).
 *   5. We can add the function offsets from the gcc_except_table
 *      to the function pointer from the FDE to get all of
 *      the try/catch blocks.
 **/
#define SHORT_FDE_HLEN 4
#define LONG_FDE_HLEN 12

static
int read_except_table_gcc3(
        const unsigned char e_ident[], mach_relative_info &mi,
        Elf_X_Shdr *eh_frame, Elf_X_Shdr *except_scn,
        std::vector<ExceptionBlock> &addresses) {
    Dwarf_Addr low_pc = 0;
    Dwarf_Off fde_offset;
    int result, ptr_size;
    const char *augmentor;
    unsigned char lpstart_format, ttype_format, table_format;
    unsigned long value, table_end, region_start, region_size, landingpad_base;
    unsigned long catch_block, action, augmentor_len;

    Dwarf_Off offset = 0, next_offset, saved_cur_offset;
    int res = 0;
    Elf_Data * eh_frame_data = eh_frame->get_data().elf_data();

    //For each CFI entry 
    do {
        Dwarf_CFI_Entry entry;
        res = dwarf_next_cfi(e_ident, eh_frame_data, true, offset, &next_offset, &entry);
        saved_cur_offset = offset; //saved in case needed later 
        offset = next_offset;

        // If no more CFI entries left in the section 
        if(res==1 && next_offset==(Dwarf_Off)-1) break;
        
        // CFI error
        if(res == -1) {
	  if (offset != saved_cur_offset) {
            continue; // Soft error, skip to the next CFI entry
          }
          // Since offset didn't advance, we can't skip this CFI entry and need to quit
          return false; 
        }

        if(dwarf_cfi_cie_p(&entry))
        {
            continue;
        }
        
        unsigned int j;
        unsigned char lsda_encoding = DW_EH_PE_absptr;
        unsigned char personality_encoding = DW_EH_PE_absptr;
        unsigned char range_encoding = DW_EH_PE_absptr;
        unsigned char *lsda_ptr = NULL;
        unsigned char *cur_augdata;
        unsigned long except_off;
        unsigned long fde_addr, cie_addr;
        unsigned char *fde_bytes, *cie_bytes;

        //After this set of computations we should have:
        // low_pc = mi.func = the address of the function that contains this FDE
        // (low_pc not being gotten here because it depends on augmentation string)
        // fde_bytes = the start of the FDE in our memory space
        // cie_bytes = the start of the CIE in our memory space
        fde_offset = saved_cur_offset;
        fde_bytes = (unsigned char *) eh_frame->get_data().d_buf() + fde_offset;

        //The LSB strays from the DWARF here, when parsing the except_eh section
        // the cie_offset is relative to the FDE rather than the start of the
        // except_eh section.
        cie_bytes = (unsigned char *) eh_frame->get_data().d_buf() + entry.fde.CIE_pointer;

        //Get the Augmentation string for the CIE
        Dwarf_CFI_Entry thisCIE;
        Dwarf_Off unused;
        dwarf_next_cfi(e_ident, eh_frame_data, true, entry.fde.CIE_pointer, &unused, &thisCIE);
        assert(dwarf_cfi_cie_p(&thisCIE));
        augmentor = thisCIE.cie.augmentation;

        //Check that the string pointed to by augmentor has a 'L',
        // meaning we have a LSDA
        augmentor_len = (augmentor == NULL) ? 0 : strlen(augmentor);
        for (j = 0; j < augmentor_len; j++) {
            if (augmentor[j] == 'L') {
                break;
            }
        }
        if (j == augmentor_len)
            //If we don't have a language specific data area, then
            // we don't care about this FDE.
            continue;

        //Some ptr encodings may be of type DW_EH_PE_pcrel, which means
        // that they're relative to their own location in the binary.
        // We'll figure out where the FDE and CIE original load addresses
        // were and use those in pcrel computations.
        fde_addr = eh_frame->sh_addr() + fde_offset;
        cie_addr = eh_frame->sh_addr() + entry.fde.CIE_pointer;

        //Extract encoding information from the CIE.
        // The CIE may have augmentation data, specified in the
        // Linux Standard Base. The augmentation string tells us how
        // which augmentation data is present.  We only care about one
        // field, a byte telling how the LSDA pointer is encoded.
        cur_augdata = const_cast<unsigned char *>(thisCIE.cie.augmentation_data);
        lsda_encoding = DW_EH_PE_omit;
        for (j = 0; j < augmentor_len; j++) {
            if (augmentor[j] == 'L') {
                lsda_encoding = *cur_augdata;
                cur_augdata++;
            } else if (augmentor[j] == 'P') {
                //We don't actually need the personality info, but we extract it
                // anyways to make sure we properly extract the LSDA.
                personality_encoding = *cur_augdata;
                cur_augdata++;
                unsigned long personality_val;
                mi.pc = cie_addr + (unsigned long) (cur_augdata - cie_bytes);
                cur_augdata += read_val_of_type(personality_encoding,
                                                &personality_val, cur_augdata, mi);
            } else if (augmentor[j] == 'R') {
                range_encoding = *cur_augdata;
                cur_augdata++;
            } else if (augmentor[j] == 'z') {
                //Do nothing, these don't affect the CIE encoding.
            } else {
                //Fruit, Someone needs to check the Linux Standard Base,
                // section 11.6 (as of v3.1), to see what new encodings
                // exist and how we should decode them in the CIE.
                dwarf_printf("WARNING: Unhandled augmentation %c\n", augmentor[j]);
                break;
            }
        }
        if (lsda_encoding == DW_EH_PE_omit)
            continue;


        //Read the LSDA pointer out of the FDE.
        // The FDE has an augmentation area, similar to the above one in the CIE.
        // Where-as the CIE augmentation tends to contain things like bytes describing
        // pointer encodings, the FDE contains the actual pointers.

        // Calculate size in bytes of PC Begin
        const unsigned char* pc_begin_start = fde_bytes + 4 /* CIE Pointer size is 4 bytes */ + 
            (Dyninst::read_memory_as<uint32_t>(fde_bytes) == 0xffffffff ? LONG_FDE_HLEN : SHORT_FDE_HLEN);
        unsigned long pc_begin_val;
        mi.pc = fde_addr + (unsigned long) (pc_begin_start - fde_bytes);
        int pc_begin_size = read_val_of_type(range_encoding, &pc_begin_val, pc_begin_start, mi);

        // Calculate size in bytes of PC Range 
        const unsigned char* pc_range_start = pc_begin_start + pc_begin_size;
        unsigned long pc_range_val;
        mi.pc = fde_addr + (unsigned long) (pc_range_start - fde_bytes);
        int pc_range_size = read_val_of_type(range_encoding, &pc_range_val, pc_range_start, mi);

        // Calculate size in bytes of the augmentation length
        const unsigned char* aug_length_start = pc_range_start + pc_range_size;
        unsigned long aug_length_value;
        mi.pc = fde_addr + (unsigned long) (aug_length_start - fde_bytes);
        auto aug_length_size = read_val_of_type(DW_EH_PE_uleb128, &aug_length_value, aug_length_start, mi);

        // Confirm low_pc
        auto pc_begin = reinterpret_cast<const unsigned char*>(entry.fde.start); 
        unsigned long low_pc_val;
        mi.pc = fde_addr + (unsigned long) (pc_begin - fde_bytes);
        read_val_of_type(range_encoding, &low_pc_val, pc_begin, mi);
        assert (low_pc_val==pc_begin_val);
        low_pc = pc_begin_val;

        // Get the augmentation data for the FDE
        cur_augdata = fde_bytes + 4 /* CIE Pointer size is 4 bytes */ + 
            (Dyninst::read_memory_as<uint32_t>(fde_bytes) == 0xffffffff ? LONG_FDE_HLEN : SHORT_FDE_HLEN) +
            pc_begin_size + pc_range_size + aug_length_size; 

        for (j=0; j<augmentor_len; j++)
        {
            if (augmentor[j] == 'L')
            {
                unsigned long lsda_val;
                mi.pc = fde_addr + (unsigned long) (cur_augdata - fde_bytes);
                ptr_size = read_val_of_type(lsda_encoding, &lsda_val, cur_augdata, mi);
                if (ptr_size == -1)
                    break;
                lsda_ptr = (unsigned char *) lsda_val;
                cur_augdata += ptr_size;
            }
            else if (augmentor[j] == 'P' ||
                     augmentor[j] == 'z' ||
                     augmentor[j] == 'R')
            {
                //These don't affect the FDE augmentation data, do nothing
            }
            else
            {
                //See the comment for the 'else' case in the above CIE parsing
                break;
            }
        }
        if (!lsda_ptr)
            //Many FDE's have an LSDA area, but then have a NULL LSDA ptr.
            // Just means there's no exception info here.
            continue;

        // Get the exception data from the section.
        Elf_X_Data data = except_scn->get_data();
        if (!data.isValid()) {
            return false;
        }

        const unsigned char *datap = (const unsigned char *) data.get_string();
        unsigned long int except_size = data.d_size();

        except_off = (unsigned long) (lsda_ptr - except_scn->sh_addr());
        if (except_off >= except_size) {
            continue;
        }

        // Read the landing pad base address.
        // If it is omitted, the base address should be
        // the entry address of the function involved
        // in the exception handling
        lpstart_format = datap[except_off++];
        if (lpstart_format != DW_EH_PE_omit) {
            // LPStart has its own encoding; it is not necessarily a ULEB128.
            mi.pc = except_scn->sh_addr() + except_off;
            result = read_val_of_type(lpstart_format, &landingpad_base,
                                      datap + except_off, mi);
            if (result <= 0 || (unsigned long) result > except_size - except_off)
                continue;
            except_off += result;
        } else {
            landingpad_base = low_pc;
        }
        if (except_off >= except_size)
            continue;
        ttype_format = datap[except_off++];
        if (ttype_format != DW_EH_PE_omit) {
            if (except_off >= except_size)
                continue;
            except_off += read_val_of_type(DW_EH_PE_uleb128, &value, datap + except_off, mi);
        }

        // This 'type' byte describes the data format of the entries in the
        // table and the format of the table_size field.
        if (except_off >= except_size)
            continue;
        table_format = datap[except_off++];
        if (except_off >= except_size)
            continue;
        mi.pc = except_scn->sh_addr() + except_off;

//  This assertion would fail:
//  assert(table_format == DW_EH_PE_uleb128);
//  result = read_val_of_type(table_format, &table_end, datap + except_off, mi);
//  This read should always be a ULEB128 read
        result = read_val_of_type(DW_EH_PE_uleb128, &table_end, datap + except_off, mi);
        if (result == -1) {
            continue;
        }
        except_off += result;
        if (except_off > except_size || table_end > except_size - except_off)
            continue;
        table_end += except_off;

        // A failed decode returns -1: never add it to the unsigned cursor.
        auto read_entry = [&](int encoding, unsigned long &decoded) {
            if (except_off >= table_end)
                return false;
            mi.pc = except_scn->sh_addr() + except_off;
            int size = read_val_of_type(encoding, &decoded, datap + except_off, mi);
            if (size <= 0 || (unsigned long) size > table_end - except_off)
                return false;
            except_off += size;
            return true;
        };

        while (except_off < table_end && except_off < except_size) {
            Offset tryStart;
            Offset tryEnd;
            Offset catchStart;

            //The entries in the gcc_except_table are the following format:
            //   <type>   region start
            //   <type>   region length
            //   <type>   landing pad
            //  uleb128   action
            //The 'region' is the try block, the 'landing pad' is the catch.
            tryStart = except_off;
            if (!read_entry(table_format, region_start))
                break;
            tryEnd = except_off;
            if (!read_entry(table_format, region_size))
                break;
            catchStart = except_off;
            if (!read_entry(table_format, catch_block) ||
                !read_entry(DW_EH_PE_uleb128, action))
                break;

            if (catch_block == 0)
                continue;
            // Call-site ranges are function-relative; only landing pads use LPStart.
            ExceptionBlock eb(region_start + low_pc, (unsigned) region_size,
                              catch_block + landingpad_base);
            eb.setTryStart(tryStart);
            eb.setTryEnd(tryEnd);
            eb.setCatchStart(catchStart);

            addresses.push_back(eb);
        }
    } while (true);

    return true;
}


struct exception_compare  {
    bool operator()(const ExceptionBlock &e1, const ExceptionBlock &e2) const {
        if (e1.tryStart() < e2.tryStart())
            return true;
        return false;
    }
};


// The size of a value in a fixed-size DW_EH_PE_* format. 0 for the LEB128
// formats, whose size is known only once the value is read, and for the
// formats that read_val_of_type does not read.
static std::ptrdiff_t fixed_size(unsigned char encoding, int word_size) {
    switch (encoding & DW_EH_PE_format_mask) {
        case DW_EH_PE_absptr:
            return word_size;
        case DW_EH_PE_udata2:
        case DW_EH_PE_sdata2:
            return sizeof(uint16_t);
        case DW_EH_PE_udata4:
        case DW_EH_PE_sdata4:
            return sizeof(uint32_t);
        case DW_EH_PE_udata8:
        case DW_EH_PE_sdata8:
            return sizeof(uint64_t);
        default:
            return 0;
    }
}

// Whether read_val_of_type, reading a value of this encoding at p, reads only
// bytes before end. A LEB128 value ends at its first byte whose continuation
// bit is clear.
static bool read_stays_before(unsigned char encoding, int word_size, const unsigned char *p,
                              const unsigned char *end) {
    switch (encoding & DW_EH_PE_format_mask) {
        case DW_EH_PE_uleb128:
        case DW_EH_PE_sleb128:
            return std::find_if(p, end, [](unsigned char c) {
                       return (c & leb128_continuation_bit) == 0;
                   }) != end;
        default:
            return fixed_size(encoding, word_size) <= end - p;
    }
}

// Reads the augmentation of a CIE. An empty string, or exactly "eh", leaves
// every encoding at its default; a string that starts with 'z' is read letter
// by letter. Any other string, or a letter after 'z' that is not known, makes
// the CIE unreadable, as the position of the fields that follow is unknown.
// GCC's unwinder (extract_cie_info in libgcc/unwind-dw2.c) is more lenient: it
// takes "eh" as a prefix, and at an unknown letter after 'z' it keeps what it
// has read.
static eh_frame_cie read_eh_frame_cie(Dwarf_CIE const &cie, mach_relative_info mi,
                                      const unsigned char *section, Address section_addr) {
    eh_frame_cie info{};
    info.code_alignment_factor = cie.code_alignment_factor;
    info.initial_instructions = cie.initial_instructions;
    info.initial_instructions_end = cie.initial_instructions_end;
    char const *augmentation{cie.augmentation};
    if (*augmentation == '\0' || std::strcmp(augmentation, "eh") == 0) {
        info.readable = true;
        return info;
    }
    if (*augmentation != 'z') {
        return info;
    }
    info.sized_augmentation = true;
    const unsigned char *data{cie.augmentation_data};
    const unsigned char *const data_end{data + cie.augmentation_data_size};
    auto read_byte = [&data, data_end](unsigned char &byte) {
        if (data >= data_end) {
            return false;
        }
        byte = *data++;
        return true;
    };
    for (char const letter : std::string(augmentation + 1)) {
        switch (letter) {
            case 'L':
                if (!read_byte(info.lsda_encoding)) {
                    return info;
                }
                break;
            case 'R':
                if (!read_byte(info.address_encoding)) {
                    return info;
                }
                break;
            case 'P': {
                unsigned char encoding{DW_EH_PE_omit};
                // read_val_of_type does not count the padding of an aligned value.
                if (!read_byte(encoding) ||
                    (encoding & DW_EH_PE_application_mask) == DW_EH_PE_aligned) {
                    return info;
                }
                if (!read_stays_before(encoding, mi.word_size, data, data_end)) {
                    return info;
                }
                unsigned long personality{0};
                mi.pc = section_addr + static_cast<Address>(data - section);
                int const size{read_val_of_type(encoding, &personality, data, mi)};
                if (size < 0) {
                    return info;
                }
                data += size;
                break;
            }
            case 'S':
                info.signal_frame = true;
                break;
            case 'B':  // AArch64 pointer authentication with the B key
            case 'G':  // AArch64 memory tagging
                break;
            default:
                return info;
        }
    }
    info.readable = true;
    return info;
}

bool Dyninst::SymtabAPI::walk_eh_frame(const unsigned char e_ident[], mach_relative_info mi,
                                       Elf_X_Shdr *eh_frame,
                                       std::function<void(eh_frame_fde const &)> const &on_fde) {
    Elf_Data *data{eh_frame->get_data().elf_data()};
    auto const *section{static_cast<const unsigned char *>(eh_frame->get_data().d_buf())};
    Address const section_addr{eh_frame->sh_addr()};
    auto address_of = [&](const unsigned char *p) {
        return section_addr + static_cast<Address>(p - section);
    };

    Dwarf_Off offset{0};
    while (true) {
        Dwarf_CFI_Entry entry{};
        Dwarf_Off next_offset{offset};
        int const res{dwarf_next_cfi(e_ident, data, true, offset, &next_offset, &entry)};
        if (res == 1) {
            return true;
        }
        if (res == -1 && next_offset == offset) {
            return false;
        }
        offset = next_offset;
        // dwarf_next_cfi moves past an entry that is malformed but has a valid length.
        if (res == -1 || dwarf_cfi_cie_p(&entry)) {
            continue;
        }

        Dwarf_CFI_Entry cie_entry{};
        Dwarf_Off cie_next{0};
        if (dwarf_next_cfi(e_ident, data, true, entry.fde.CIE_pointer, &cie_next, &cie_entry) != 0 ||
            !dwarf_cfi_cie_p(&cie_entry)) {
            continue;
        }
        eh_frame_fde fde{};
        fde.cie = read_eh_frame_cie(cie_entry.cie, mi, section, section_addr);
        unsigned char const encoding{fde.cie.address_encoding};
        unsigned char const application{static_cast<unsigned char>(encoding & DW_EH_PE_application_mask)};
        if (!fde.cie.readable || (encoding & DW_EH_PE_indirect) != 0 ||
            (application != DW_EH_PE_absptr && application != DW_EH_PE_pcrel)) {
            continue;
        }
        // No producer uses a LEB128 format for an initial location.
        std::ptrdiff_t const size{fixed_size(encoding, mi.word_size)};
        if (size == 0 || entry.fde.end - entry.fde.start < 2 * size) {
            continue;
        }

        // The initial location uses the whole encoding; the address range only
        // its format, as it is a length.
        unsigned long value{0};
        mi.pc = address_of(entry.fde.start);
        read_val_of_type(encoding, &value, entry.fde.start, mi);
        fde.low_pc = value;
        read_val_of_type(encoding & DW_EH_PE_format_mask, &value, entry.fde.start + size, mi);
        fde.length = value;

        fde.instructions_end = entry.fde.end;
        if (fde.cie.sized_augmentation) {
            const unsigned char *length_field{entry.fde.start + 2 * size};
            if (read_stays_before(DW_EH_PE_uleb128, mi.word_size, length_field, entry.fde.end)) {
                unsigned long length{0};
                int const length_size{read_val_of_type(DW_EH_PE_uleb128, &length, length_field, mi)};
                const unsigned char *augmentation{length_field + length_size};
                if (length <= static_cast<unsigned long>(entry.fde.end - augmentation)) {
                    fde.augmentation_data = augmentation;
                    fde.augmentation_data_addr = address_of(augmentation);
                    fde.instructions = augmentation + length;
                }
            }
        } else {
            fde.instructions = entry.fde.start + 2 * size;
        }
        on_fde(fde);
    }
}

std::vector<AddressRange> ObjectELF::getEHFrameRanges() const {
    std::vector<AddressRange> ranges;
    // In an object file the initial locations are not final: the linker fills
    // them in from the relocations of .eh_frame, which are not applied here.
    // What the field holds before that depends on the target (zero with RELA
    // on x86_64, the addend with REL on i386), so no range can be trusted.
    if (eh_frame_scn_ == nullptr || isUnlinkedObjectFile()) {
        return ranges;
    }
    mach_relative_info mi{};
    mi.word_size = eh_frame_scn_->wordSize();
    mi.big_input = elfHdr->e_endian();
    auto const e_ident{eh_frame_scn_->isFromDebugFile() ? dwarf->debugLinkFile()->e_ident()
                                                        : elfHdr->e_ident()};

    // A part of a function that the compiler split off (foo.cold) is entered
    // by a jump from the function, inside the function's frame, and its FDE
    // describes that frame from its first byte: with rules before the first
    // advance of the location, or with the initial instructions of a CIE of
    // its own. At a function's entry nothing has run yet, so its FDE has no
    // such rules and its CIE has the initial instructions that every function
    // shares. A split-off part comes with the FDE of the function it belongs
    // to, so the initial instructions that most FDEs use are those of an entry.
    auto rules_at_start = [&](eh_frame_fde const &fde) {
        auto const *op{std::find_if(fde.instructions, fde.instructions_end,
                                    [](unsigned char c) { return c != DW_CFA_nop; })};
        if (op == fde.instructions_end) {
            return false;
        }
        return (*op & DW_CFA_primary_mask) != DW_CFA_advance_loc &&
               *op != DW_CFA_advance_loc1 && *op != DW_CFA_advance_loc2 &&
               *op != DW_CFA_advance_loc4;
    };
    // What the CFA can be after the first byte of a function, on x86 and
    // x86_64; on other architectures no bound is used. At a function's entry
    // the CFA is the stack pointer plus the return address that the call
    // pushed, one stack slot. Of the one-byte instructions that move the stack
    // pointer, only a push (of a register or of the flags) grows the frame, by
    // one slot. Pop, popf and ret shrink it, and leave sets the stack pointer
    // from the frame pointer, which at an entry is the caller's, above it. No
    // one-byte instruction makes another register the base of the frame: the
    // shortest copy of the stack pointer to the frame pointer takes 2 bytes on
    // i386 and 3 on x86_64.
    struct one_byte_entry {
        bool bounded;
        // The DWARF number of the stack pointer, from the target's psABI.
        unsigned long stack_pointer;
        Address max_cfa_offset;
    };
    one_byte_entry const after_one_byte{[](Dyninst::Architecture arch) -> one_byte_entry {
        constexpr Address x86_stack_slot{4};
        constexpr Address x86_64_stack_slot{8};
        constexpr unsigned long x86_esp{4};
        constexpr unsigned long x86_64_rsp{7};
        // The return address and one push.
        constexpr Address slots_after_one_push{2};
        switch (arch) {
            case Dyninst::Arch_x86:
                return {true, x86_esp, slots_after_one_push * x86_stack_slot};
            case Dyninst::Arch_x86_64:
                return {true, x86_64_rsp, slots_after_one_push * x86_64_stack_slot};
            default:
                return {false, 0, 0};
        }
    }(getArch())};
    // GCC 8 begins a split-off part that only an exception handler enters with
    // a one-byte nop, so the rules that describe the function's frame come
    // after that byte, where rules_at_start does not look. A CFA there that one
    // byte at an entry cannot produce, based on another register than the
    // stack pointer or at a larger offset from it, shows that the frame was
    // already built. Only the forms that GCC emits there are recognized: a
    // DW_CFA_advance_loc, then DW_CFA_def_cfa_offset, DW_CFA_def_cfa or
    // DW_CFA_def_cfa_register.
    auto frame_before_first_byte = [&](eh_frame_fde const &fde) {
        constexpr Address one_byte{1};
        if (!after_one_byte.bounded) {
            return false;
        }
        auto const *op{std::find_if(fde.instructions, fde.instructions_end,
                                    [](unsigned char c) { return c != DW_CFA_nop; })};
        if (op == fde.instructions_end || (*op & DW_CFA_primary_mask) != DW_CFA_advance_loc) {
            return false;
        }
        Address const advance{(*op & static_cast<unsigned char>(~DW_CFA_primary_mask)) *
                              fde.cie.code_alignment_factor};
        ++op;
        if (advance != one_byte || op == fde.instructions_end) {
            return false;
        }
        unsigned char const rule{*op};
        ++op;
        auto read_uleb = [&](unsigned long &value) {
            if (!read_stays_before(DW_EH_PE_uleb128, mi.word_size, op, fde.instructions_end)) {
                return false;
            }
            op += read_val_of_type(DW_EH_PE_uleb128, &value, op, mi);
            return true;
        };
        unsigned long reg{after_one_byte.stack_pointer};
        unsigned long cfa_offset{0};
        switch (rule) {
            case DW_CFA_def_cfa_offset:
                return read_uleb(cfa_offset) && cfa_offset > after_one_byte.max_cfa_offset;
            case DW_CFA_def_cfa:
                return read_uleb(reg) && read_uleb(cfa_offset) &&
                       (reg != after_one_byte.stack_pointer ||
                        cfa_offset > after_one_byte.max_cfa_offset);
            case DW_CFA_def_cfa_register:
                return read_uleb(reg) && reg != after_one_byte.stack_pointer;
            default:
                return false;
        }
    };
    // Nops pad the initial instructions to the CIE's alignment.
    auto initial_state = [](eh_frame_cie const &cie) {
        using reverse = std::reverse_iterator<const unsigned char *>;
        auto const last{std::find_if(reverse(cie.initial_instructions_end),
                                     reverse(cie.initial_instructions),
                                     [](unsigned char c) { return c != DW_CFA_nop; })};
        return std::string(cie.initial_instructions, last.base());
    };

    struct candidate {
        AddressRange range;
        std::string initial_state;
    };
    std::vector<candidate> candidates;
    using state_uses = std::map<std::string, std::size_t>;
    state_uses uses;
    auto add_candidate = [&](eh_frame_fde const &fde) {
        // An FDE whose code the linker discarded keeps a zero initial location
        // or a zero length. A signal frame's FDE starts one byte before its
        // trampoline (the unwinder looks up the return address minus one), so
        // its start is not the start of code.
        if (fde.low_pc == 0 || fde.length == 0 || fde.cie.signal_frame ||
            fde.low_pc + fde.length < fde.low_pc || fde.instructions == nullptr ||
            rules_at_start(fde) || frame_before_first_byte(fde)) {
            return;
        }
        candidates.push_back({AddressRange(fde.low_pc, fde.low_pc + fde.length),
                              initial_state(fde.cie)});
        ++uses[candidates.back().initial_state];
    };
    if (!walk_eh_frame(e_ident, mi, eh_frame_scn_, add_candidate)) {
        dwarf_printf("%s: malformed .eh_frame entry after %zu candidate FDEs\n",
                     mf->filename().c_str(), candidates.size());
    }

    auto const entry_state{std::max_element(
        uses.begin(), uses.end(),
        [](state_uses::value_type const &a, state_uses::value_type const &b) {
            return a.second < b.second;
        })};
    for (auto const &c : candidates) {
        if (c.initial_state == entry_state->first) {
            ranges.push_back(c.range);
        }
    }
    return ranges;
}

/**
 * Finds the addresses of catch blocks in a g++ generated elf file.
 *  'except_scn' should point to the .gcc_except_table section
 *  'eh_frame' should point to the .eh_frame section
 *  the addresses will be pushed into 'addresses'
 **/
bool ObjectELF::find_catch_blocks(Elf_X_Shdr *eh_frame,
                               Elf_X_Shdr *except_scn,
                               Address txtaddr, Address dataaddr,
                               std::vector<ExceptionBlock> & catch_addrs)
{
    bool result = false;

    if (except_scn == NULL) {
        //likely to happen if we're not using gcc
        return true;
    }

    mach_relative_info mi;
    mi.text = txtaddr;
    mi.data = dataaddr;
    mi.pc = 0x0;
    mi.func = 0x0;
    mi.word_size = eh_frame->wordSize();
    mi.big_input = elfHdr->e_endian();

    Elf_X *elfHdrDbg = dwarf->debugLinkFile();
    auto e_ident = (!eh_frame->isFromDebugFile()) ? elfHdr->e_ident() : elfHdrDbg->e_ident();
    result = read_except_table_gcc3(e_ident, mi, eh_frame, except_scn, catch_addrs);

    sort(catch_addrs.begin(),catch_addrs.end(),exception_compare());

    return result;
}

#endif

ObjectELF::ObjectType ObjectELF::objType() const {
    return obj_type_;
}

void ObjectELF::addModule(SymtabAPI::Module* m) {
  associated_symtab->addModule(m);
}

void ObjectELF::getModuleLanguageInfo(dyn_hash_map<string, supportedLanguages> *mod_langs) {
    string working_module;
    string mod_string;

    if (hasDwarfInfo()) {
        Dwarf **dbg_ptr = dwarf->type_dbg();
        if (!dbg_ptr) return;
        Dwarf *&dbg = *dbg_ptr;

        Dwarf_Die moduleDIE;
        Dwarf_Attribute languageAttribute;

        /* Only .debug_info for now, not .debug_types */
        size_t cu_header_size;
        for (Dwarf_Off cu_off = 0, next_cu_off;
                dwarf_nextcu(dbg, cu_off, &next_cu_off, &cu_header_size,
                    NULL, NULL, NULL) == 0;
                cu_off = next_cu_off)
        {
            Dwarf_Off cu_die_off = cu_off + cu_header_size;
            Dwarf_Die *cu_die_p;
            cu_die_p = dwarf_offdie(dbg, cu_die_off, &moduleDIE);
            if (cu_die_p == NULL) break;

            if (!DwarfDyninst::is_full_unit(moduleDIE)) {
                continue;
            }

            /* Extract the name of this module. */
            auto moduleName = DwarfDyninst::die_name(moduleDIE);

            auto attr_p = dwarf_attr(&moduleDIE, DW_AT_language, &languageAttribute);
            if (attr_p == NULL) {
                break;
            }

            Dwarf_Word languageConstant;
            int status = dwarf_formudata(&languageAttribute, &languageConstant);
            if (status != 0) {
                break;
            }

            switch (languageConstant) {
                case DW_LANG_C:
                case DW_LANG_C89:
                case DW_LANG_C99:
                    case DW_LANG_C11:
                    (*mod_langs)[moduleName] = lang_C;
                    break;
                case DW_LANG_C_plus_plus:
                    case DW_LANG_C_plus_plus_03:
                    case DW_LANG_C_plus_plus_11:
                    case DW_LANG_C_plus_plus_14:
                    (*mod_langs)[moduleName] = lang_CPlusPlus;
                    break;
                case DW_LANG_Fortran77:
                case DW_LANG_Fortran90:
                case DW_LANG_Fortran95:
                case DW_LANG_Fortran03:
                case DW_LANG_Fortran08:
                    (*mod_langs)[moduleName] = lang_Fortran;
                    break;
                default:
                    /* We know what the language is but don't care. */
                    break;
            } /* end languageConstant switch */
        }
    }
}

bool ObjectELF::getSegments(vector<Segment> &segs) const {
    unsigned i;
    for (i = 0; i < regions_.size(); i++) {
        if ((regions_[i]->getRegionName() == ".text") || (regions_[i]->getRegionName() == ".init") ||
            (regions_[i]->getRegionName() == ".fini") ||
            (regions_[i]->getRegionName() == ".rodata") || (regions_[i]->getRegionName() == ".plt") ||
            (regions_[i]->getRegionName() == ".data")) {
            Segment seg{};
            seg.data = regions_[i]->getPtrToRawData();
            seg.loadaddr = regions_[i]->getDiskOffset();
            seg.size = regions_[i]->getDiskSize();
            seg.name = regions_[i]->getRegionName();
            segs.push_back(seg);
        }
    }
    return true;
}


bool ObjectELF::emitDriver(string fName, std::set<Symbol *> &allSymbols, unsigned) {
    if (elfHdr->e_ident()[EI_CLASS] == ELFCLASS32) {
        Dyninst::SymtabAPI::emitElf<Dyninst::SymtabAPI::ElfTypes32> *em =
                new Dyninst::SymtabAPI::emitElf<Dyninst::SymtabAPI::ElfTypes32>(elfHdr, isStripped, this, err_func_,
                                                                                associated_symtab);
        bool ok{em->driver(fName, allSymbols)};
        delete em;
        return ok;
    } else if (elfHdr->e_ident()[EI_CLASS] == ELFCLASS64) {
        Dyninst::SymtabAPI::emitElf<Dyninst::SymtabAPI::ElfTypes64> *em =
                new Dyninst::SymtabAPI::emitElf<Dyninst::SymtabAPI::ElfTypes64>(elfHdr, isStripped, this, err_func_,
                                                                                associated_symtab);
        bool ok{em->driver(fName, allSymbols)};
        delete em;
        return ok;
    }
    return false;
}

const char *ObjectELF::interpreter_name() const {
    return interpreter_name_;
}

void ObjectELF::parseLineInfoForCU(Offset offset_, LineInformation* li_for_module)
{
    Dwarf_Die cuDIE{};
    if(!DwarfDyninst::find_cu(*dwarf->type_dbg(), offset_, &cuDIE)) {
        lineinfo_printf("No CU found at offset 0x%zx: %s\n", offset_, dwarf_errmsg(dwarf_errno()));
        return;
    }

    /* Acquire this CU's source lines. */
    Dwarf_Lines *lineBuffer;
    Dwarf_Attribute attr2;
    size_t lineCount;
    auto comp_name = dwarf_formstring( dwarf_attr(&cuDIE, DW_AT_name, &attr2) );
    int status = dwarf_getsrclines(&cuDIE, &lineBuffer, &lineCount);
    lineinfo_printf("Compilation Unit name: %s\n", std::string( comp_name ? comp_name : "" ).c_str());

    /* It's OK for a CU not to have line information. */
    if (status != 0) {
        return;
    }

    StringTablePtr strings(li_for_module->getStrings());
    boost::unique_lock<dyn_mutex> l(strings->lock);
    Dwarf_Files *files;
    size_t offset = strings->size();
    size_t filecount;
    status = dwarf_getsrcfiles(&cuDIE, &files, &filecount);
    if (status != 0) {
        // It could happen the line table is present,
        // but there is no line in the table
        return;
    }

    // get comp_dir in case need to make absolute paths
    Dwarf_Attribute attr;
    const char * comp_dir = dwarf_formstring( dwarf_attr(&cuDIE, DW_AT_comp_dir, &attr) );
    std::string comp_dir_str( comp_dir ? comp_dir : "" );

    // lambda function to convert relative to absolute path
    auto convert_to_absolute = [&comp_dir_str](const char * &filename) -> std::string
    {
        if(!filename) return "";
        std::string s_name(filename);

        // change to absolute if it's relative
        if(filename[0]!='/')
        {
            s_name = comp_dir_str + "/" + s_name;
        }
        return s_name;
    };

    using namespace boost::filesystem;
    for(size_t i = 0; i < filecount; i++)
    {
        auto filename = dwarf_filesrc(files, i, nullptr, nullptr);
        if(!filename) continue;
        auto result = convert_to_absolute(filename);
        filename = result.c_str();

        string f = path(filename).filename().string();
        auto tmp = strrchr(filename, '/');
        if(tmp) ++tmp;

        if(truncateLineFilenames && tmp)
        {
            strings->emplace_back(tmp, tmp);
        }
        else
        {
            strings->emplace_back(filename,f);
        }
    }
    li_for_module->setStrings(strings);

    /* The 'lines' returned are actually interval markers; the code
     generated from lineNo runs from lineAddr up to but not including
     the lineAddr of the next line. */
    Offset baseAddr = getBaseAddress();

    Dwarf_Addr cu_high_pc = 0;
    dwarf_highpc(&cuDIE, &cu_high_pc);

    /* Iterate over this CU's source lines. */
    open_statement current_line;
    open_statement current_statement;
    int count=0;
    for (size_t i = 0; i < lineCount; i++) {
        auto line = dwarf_onesrcline(lineBuffer, i);

        /* Acquire the line number, address, source, and end of sequence flag. */
        status = dwarf_lineno(line, &current_statement.line_number);
        if (status != 0) {
        	lineinfo_printf("dwarf_lineno failed\n");
            continue;
        }

        status = dwarf_linecol(line, &current_statement.column_number);
        if (status != 0) { current_statement.column_number = 0; }

        status = dwarf_lineaddr(line, &current_statement.start_addr);
        if (status != 0) {
        	lineinfo_printf("dwarf_lineaddr failed\n");
            continue;
        }

        current_statement.start_addr += baseAddr;

        if (dwarf->debugLinkFile()) {
            Offset new_lineAddr;
            bool result = convertDebugOffset(current_statement.start_addr, new_lineAddr);
            if (result)
                current_statement.start_addr = new_lineAddr;
        }

        const char *file_name = dwarf_linesrc(line, NULL, NULL);
        if (!file_name) {
        	lineinfo_printf("dwarf_linesrc - empty name\n");
            continue;
        }

        // search filename index
        std::string file_name_str(convert_to_absolute(file_name));
        int index = -1;
        for (size_t idx = offset; idx < strings->size(); ++idx) {
            if ((*strings)[idx].str == file_name_str) {
                index = idx;
                break;
            }
        }
        if (index == -1) {
        	lineinfo_printf("dwarf_linesrc didn't find index\n");
            continue;
        }
        current_statement.string_table_index = index;

        bool isEndOfSequence;
        status = dwarf_lineendsequence(line, &isEndOfSequence);
        if (status != 0) {
        	lineinfo_printf("dwarf_lineendsequence failed\n");
            continue;
        }
        if (i == lineCount - 1) {
            isEndOfSequence = true;
        }
        bool isStatement;
        status = dwarf_linebeginstatement(line, &isStatement);
        if (status != 0) {
        	lineinfo_printf("dwarf_linebeginstatement failed\n");
            continue;
        }
        if (current_line.uninitialized()) {
            current_line = current_statement;
            lineinfo_printf("current_line uninitialized\n");
        } else {
            current_line.end_addr = current_statement.start_addr;
            if(current_line.sameFileLineColumn(current_statement))
            	lineinfo_printf("sameFileLineColumn\n");
            if (!current_line.sameFileLineColumn(current_statement) ||
                    isEndOfSequence) {
            	auto success = li_for_module->addLine((unsigned int)(current_line.string_table_index),
                        (unsigned int)(current_line.line_number),
                        (unsigned int)(current_line.column_number),
                        current_line.start_addr, current_line.end_addr);
            	lineinfo_printf("[%lu, %lu) %s:%d %s\n", current_line.start_addr, current_line.end_addr,
            			((*strings)[current_line.string_table_index]).str.c_str(), current_line.line_number, (success?" inserted":" not"));
                current_line = current_statement;

                if (success) count++;
            }
        }
        if (isEndOfSequence) {
            current_line.reset();
            lineinfo_printf("reset current_line\n");
        }
    } // end for
    lineinfo_printf("amount of line info added: %d\n", count);
}


void
dumpLineWithInlineContext
(
 open_statement &saved_statement,
 vector<open_statement> &inline_context
)
{
  saved_statement.dump(cout, true);
  if (inline_context.size()) {
    for (unsigned int i = inline_context.size(); i > 0; i--) {
      inline_context[i -1].dump(cout, false);
    }
  }
}


void
ObjectELF::recordLine
(
 Region *debug_str,
 open_statement &saved_statement,
 vector<open_statement> &inline_context
)
{
  lineinfo_printf("ObjectELF::recordLine for [%lx, %lx)\n", saved_statement.start_addr, saved_statement.end_addr);
  // record line map entry
  li_for_object->addLine((unsigned int)(saved_statement.string_table_index),
			 (unsigned int)(saved_statement.line_number),
			 (unsigned int)(saved_statement.column_number),
			 saved_statement.start_addr, saved_statement.end_addr);    
  // record inline context, if any
  if (debug_str != nullptr && inline_context.size()) {

    // We only do a lookup when the current function does not contain the current range    
    if (containingFunc == nullptr || 
        containingFunc->getOffset() >= saved_statement.start_addr ||
        containingFunc->getOffset() + containingFunc->getSize() < saved_statement.start_addr) {
        if (containingFunc != nullptr) {
            associated_symtab->addFunctionRange(containingFunc, 0);
        }

        associated_symtab->getContainingFunction(saved_statement.start_addr, containingFunc);
        if (containingFunc == nullptr) {
            lineinfo_printf("Cannot find function contains range [%lx, %lx)\n", saved_statement.start_addr, saved_statement.end_addr);
            return;
        }  
    }
    
    FunctionBase* cur = static_cast<FunctionBase*>(containingFunc);
    StringTablePtr strings(li_for_object->getStrings());

    // Record all inline call sites
    for (unsigned int i = 0; i < inline_context.size() - 1; ++i) {          
      cur = recordAnInlinedFunction(
          inline_context[i],
          inline_context[i + 1],
          strings,
          cur,
          saved_statement.start_addr,
          saved_statement.end_addr);
    }
    recordAnInlinedFunction(
        *(inline_context.rbegin()),
        saved_statement,
        strings,
        cur,
        saved_statement.start_addr,
        saved_statement.end_addr);
  }

  if (common_debug_lineinfo) {
    dumpLineWithInlineContext(saved_statement, inline_context);
  }
}

InlinedFunction* ObjectELF::recordAnInlinedFunction(
    open_statement& caller,
    open_statement& callee,
    StringTablePtr strings,
    FunctionBase *parent,
    Dwarf_Addr start,
    Dwarf_Addr end
) {
    InlinedFunction *ifunc = new InlinedFunction(parent);

    // Use the filename and line number from the caller 
    const string& src_file = (*strings)[caller.string_table_index].str;                
    ifunc->callsite_file_number = strings->project<0>(strings->get<1>().insert(StringTableEntry(src_file,"")).first) - strings->begin();      
    ifunc->callsite_line = caller.line_number;
    
    // Use the function name from the callee
    if (callee.funcname != nullptr) {
        ifunc->addMangledName(callee.funcname, true, true);
    }
    ifunc->ranges.emplace_back(FuncRange(start, end - start, ifunc));
    return ifunc;
}


void
ObjectELF::lookupInlinedContext
(
 vector<open_statement> &inline_context,
 open_statement &saved_statement
)
{
  // If we encounter an unseen inline context,
  // the current inlining call path is stored with the inline context id.
  // Otherwise, we replace current context with the stored one
  void* c = (void*)saved_statement.context;
  if (c != nullptr) {
    if (contextMap.find(c) == contextMap.end()) {
        contextMap[c] = inline_context;
    } else {
        inline_context = contextMap[c];
    }
  }
}


LineInformation* ObjectELF::parseLineInfoForObject(StringTablePtr strings)
{
    Region *debug_str = nullptr;
    std::string debug_str_secname = ".debug_str";
    associated_symtab->findRegion(debug_str, debug_str_secname);

    boost::lock_guard<Object> guard(*this);

    if (li_for_object) {
        // The line information for this object has been parsed.
        return li_for_object;
    }
    li_for_object = new LineInformation();
    li_for_object->setStrings(strings);
    /* Initialize libdwarf. */
    Dwarf **dbg_ptr = dwarf->type_dbg();
    if (!dbg_ptr) return li_for_object;
    Dwarf *dbg = *dbg_ptr;

    Dwarf_Off off, next_off = 0;
    Dwarf_CU *cu = NULL;

    Dwarf_Files *files;
    size_t fileCount;

    Dwarf_Lines * lineBuffer;
    size_t lineCount;

    int status;

    while (1) {

    status = dwarf_next_lines(dbg, off = next_off, &next_off, &cu,
                              &files, &fileCount, &lineBuffer, &lineCount);

    if (status != 0) break;
      

    boost::unique_lock<dyn_mutex> l(strings->lock);
    size_t offset = strings->size();

    using namespace boost::filesystem;
    for(size_t i = 0; i < fileCount; i++)
    {
        auto filename = dwarf_filesrc(files, i, nullptr, nullptr);
        if(!filename) continue;

        string f = path(filename).filename().string();
        auto tmp = strrchr(filename, '/');
        if(tmp) ++tmp;

        if(truncateLineFilenames && tmp)
        {
            strings->emplace_back(tmp,tmp);
        }
        else
        {
            strings->emplace_back(filename,f);
        }
    }
    li_for_object->setStrings(strings);
    /* The 'lines' returned are actually interval markers; the code
     generated from lineNo runs from lineAddr up to but not including
     the lineAddr of the next line. */

    Offset baseAddr = getBaseAddress();

    /* Iterate over this object's source lines. */
    open_statement saved_statement;
    open_statement current_statement;

    vector<open_statement> inline_context;
    // The line map may contain un-relocated entries,
    // which often corresponds to dead code.
    // If we find line map entries with zero address,
    // we ignore them until the end of sequence
    bool isZeroAddress = false;
    for(size_t i = 0; i < lineCount; i++ )
    {
        auto line = dwarf_onesrcline(lineBuffer, i);

        /* Acquire the line number, address, source, and end of sequence flag. */
        status = dwarf_lineno(line, &current_statement.line_number);
        if ( status != 0 ) {
            cout << "dwarf_lineno failed" << endl;
            continue;
        }

        status = dwarf_linecol(line, &current_statement.column_number);
        if ( status != 0 ) { current_statement.column_number = 0; }

        status = dwarf_lineaddr(line, &current_statement.start_addr);
        if ( status != 0 )
        {
            cout << "dwarf_lineaddr failed" << endl;
            continue;
        }
        if (current_statement.start_addr == 0) {
            isZeroAddress = true;
            containingFunc = nullptr;
        }

        current_statement.start_addr += baseAddr;

        if (dwarf->debugLinkFile()) {
            Offset new_lineAddr;
            bool result = convertDebugOffset(current_statement.start_addr, new_lineAddr);
            if (result)
                current_statement.start_addr = new_lineAddr;
        }

        const char * file_name = dwarf_linesrc(line, NULL, NULL);
        if ( !file_name ) {
            cout << "dwarf_linesrc - empty name" << endl;
            continue;
        }

        // search filename index
        std::string file_name_str(file_name);
        int index = -1;
        for(size_t idx = offset; idx < strings->size(); ++idx)
        {
            if((*strings)[idx].str==file_name_str)
            {
                index = idx;
                break;
            }
        }
        if( index == -1 ) {
            cout << "dwarf_linesrc didn't find index" << endl;
            continue;
        }
        current_statement.string_table_index = index;

        bool isEndOfSequence;
        status = dwarf_lineendsequence(line, &isEndOfSequence);
        if ( status != 0 ) {
            cout << "dwarf_lineendsequence failed" << endl;
            continue;
        }
        if(i == lineCount - 1) {
            isEndOfSequence = true;
        }
        bool isStatement;
        status = dwarf_linebeginstatement(line, &isStatement);
        if(status != 0) {
            cout << "dwarf_linebeginstatement failed" << endl;
            continue;
        }

        // Only attempt to parse inlining context and inline function name
        // when there is a .debug_str section.
        if (debug_str != nullptr) {
            current_statement.context = dwarf_linecontext(lineBuffer, line);
            current_statement.funcname = dwarf_linefunctionname(dbg, line);
        }

        if (!isZeroAddress && saved_statement.uninitialized()) {
            saved_statement = current_statement;
        } else if (!isZeroAddress) {
            bool pushed = false;
            saved_statement.end_addr = current_statement.start_addr;
            if (saved_statement.context || current_statement.context) {
                // if saved_statement.context is non-zero, we need to remove any previously
                // recorded inlined context that matches saved_statement.context or is
                // nexted inside the matching context
                lookupInlinedContext(inline_context, saved_statement);

                // record saved_statement and its inlining context if any addresses fall
                // between saved_statement and current_statement.
                if (current_statement.start_addr != saved_statement.start_addr)
                    recordLine (debug_str, saved_statement, inline_context);

                // record saved_statement as inlined context for current_statement`
                inline_context.push_back(saved_statement);
                pushed = true;
            }
            if ((!saved_statement.sameFileLineColumn(current_statement) || isEndOfSequence)) {

                if (!pushed) {
                // we didn't add saved_statement to the inlined context of current_statement,
                // so a line map entry for saved_statement needs to be recorded
                    recordLine (debug_str, saved_statement, inline_context);
                }

                if (current_statement.context == 0) {
                    // a line map statement with context 0 clears all inlined context.
                    // remove all inlined context entries in the vector.
                    inline_context.resize(0);
                }

                saved_statement = current_statement;
            }
        }
        if (isEndOfSequence) {
            isZeroAddress = false;
            saved_statement.reset();
            contextMap.clear();
            if (containingFunc != nullptr) {
                associated_symtab->addFunctionRange(containingFunc, 0);
            }
        }
    }
    }
    return li_for_object;
}


void ObjectELF::parseLineInfoForAddr(Offset addr_to_find) {
    Dwarf **dbg_ptr = dwarf->line_dbg();
    if (!dbg_ptr)
        return;
    auto *m = associated_symtab->getContainingModule(addr_to_find);
    if(m) m->parseLineInformation();
    // no mod for offset means no line info for sure if we've parsed all ranges...
}

bool ObjectELF::hasDebugInfo()
{
    Region *unused;
    std::string debug_info = ".debug_info";
    bool hasDebugInfo = associated_symtab->findRegion(unused, debug_info);
    return hasDebugInfo;
}

// Dwarf Debug Format parsing
void ObjectELF::parseDwarfFileLineInfo()
{

    vector<Module*> mods;
    associated_symtab->getAllModules(mods);
    for (auto mod = mods.begin();
         mod != mods.end();
         ++mod) {
        (*mod)->parseLineInformation();
    }
} /* end parseDwarfFileLineInfo() */

void ObjectELF::parseFileLineInfo() {
    if (parsedAllLineInfo) return;

    parseDwarfFileLineInfo();
    parsedAllLineInfo = true;

}

void ObjectELF::parseTypeInfo() {
#if defined(TIMED_PARSE)
    struct timeval starttime;
  gettimeofday(&starttime, NULL);
#endif

    Dwarf **typeInfo = dwarf->type_dbg();
    if (!typeInfo) return;
    DwarfWalker walker(associated_symtab, *typeInfo);
    walker.parse();
#if defined(TIMED_PARSE)
    struct timeval endtime;
  gettimeofday(&endtime, NULL);
  unsigned long lstarttime = starttime.tv_sec * 1000 * 1000 + starttime.tv_usec;
  unsigned long lendtime = endtime.tv_sec * 1000 * 1000 + endtime.tv_usec;
  unsigned long difftime = lendtime - lstarttime;
  double dursecs = difftime/(1000 );
  cout << __FILE__ << ":" << __LINE__ <<": parseTypes("<< obj->file()
       <<") took "<< dursecs <<" msecs" << endl;
#endif
}

bool sort_dbg_map(const ObjectELF::DbgAddrConversion_t &a,
                  const ObjectELF::DbgAddrConversion_t &b) {
    return (a.dbg_offset < b.dbg_offset);
}

bool ObjectELF::convertDebugOffset(Offset off, Offset &new_off)
{
    dyn_mutex::unique_lock l(dsm_lock);
    int hi = DebugSectionMap.size();

    if (hi == 0) {
      // DebugSectionMap is empty; handle this case separately
      DbgSectionMapSorted = true;
      return true;
    }

    // invariant: DebugSectionMap is non-empty

    if (!DbgSectionMapSorted) {
        std::sort(DebugSectionMap.begin(), DebugSectionMap.end(), sort_dbg_map);
        DbgSectionMapSorted = true;
    }

    int low = 0;
    int cur = -1;

    for (;;) {
        int last_cur = cur;
        cur = (low + hi) / 2;
        if (cur == last_cur) {
            new_off = off;
            return true;
        }

        const DbgAddrConversion_t &cur_d = DebugSectionMap[cur];

        if (off >= cur_d.dbg_offset && off < cur_d.dbg_offset + cur_d.dbg_size) {
            new_off = off - cur_d.dbg_offset + cur_d.orig_offset;
            return true;
        } else if (off > cur_d.dbg_offset) {
            low = cur;
        } else if (off < cur_d.dbg_offset) {
            hi = cur;
        }
    }

}

void ObjectELF::insertPrereqLibrary(std::string libname) {
    prereq_libs.insert(libname);
}

bool ObjectELF::removePrereqLibrary(std::string libname) {
    rmd_deps.push_back(libname);
    return true;
}

std::vector<std::string> &ObjectELF::libsRMd() {
    return rmd_deps;
}

void ObjectELF::insertDynamicEntry(long name, long value) {
    new_dynamic_entries.push_back(std::pair<long, long>(name, value));
}

// Parses sections with relocations and links these relocations to
// existing symbols
bool ObjectELF::parse_all_relocations(Elf_X_Shdr *dynsym_scnp,
                                   Elf_X_Shdr *dynstr_scnp, Elf_X_Shdr *symtab_scnp,
                                   Elf_X_Shdr *strtab_scnp) {
    // Setup symbol table access
    Offset dynsym_offset = 0;
    Elf_X_Data dynsym_data, dynstr_data;
    Elf_X_Sym dynsym;
    const char *dynstr = NULL;
    if (dynsym_scnp && dynstr_scnp) {
        dynsym_offset = dynsym_scnp->sh_offset();
        dynsym_data = dynsym_scnp->get_data();
        dynstr_data = dynstr_scnp->get_data();
        if (!(dynsym_data.isValid() && dynstr_data.isValid())) {
            return false;
        }
        dynsym = dynsym_data.get_sym();
        dynstr = dynstr_data.get_string();
    }

    Offset symtab_offset = 0;
    Elf_X_Data symtab_data, strtab_data;
    Elf_X_Sym symtab;
    const char *strtab = NULL;
    if (symtab_scnp && strtab_scnp) {
        symtab_offset = symtab_scnp->sh_offset();
        symtab_data = symtab_scnp->get_data();
        strtab_data = strtab_scnp->get_data();
        if (!(symtab_data.isValid() && strtab_data.isValid())) {
            return false;
        }
        symtab = symtab_data.get_sym();
        strtab = strtab_data.get_string();
    }

    if (dynstr == NULL && strtab == NULL) return false;

    // Symbols are only truly uniquely idenfitied by their index in their
    // respective symbol table (this really applies to the symbols associated
    // with sections) So, a map for each symbol table needs to be built so a
    // relocation can be associated with the correct symbol
    dyn_hash_map<int, Symbol *> symtabByIndex;
    dyn_hash_map<int, Symbol *> dynsymByIndex;

    dyn_c_hash_map<std::string, std::vector<Symbol *> >::iterator symVec_it;
    for (symVec_it = symbols_.begin(); symVec_it != symbols_.end(); ++symVec_it) {
        std::vector<Symbol *>::iterator sym_it;
        for (sym_it = symVec_it->second.begin(); sym_it != symVec_it->second.end(); ++sym_it) {
            // Skip any symbols pointing to the undefined symbol entry
            if ((*sym_it)->getIndex() == STN_UNDEF) {
                continue;
            }
            if ((*sym_it)->isDebug()) {
                continue;
            }

            std::pair<dyn_hash_map<int, Symbol *>::iterator, bool> result;
            if ((*sym_it)->isInDynSymtab()) {
                result = dynsymByIndex.insert(std::make_pair((*sym_it)->getIndex(), (*sym_it)));
            } else {
                result = symtabByIndex.insert(std::make_pair((*sym_it)->getIndex(), (*sym_it)));
            }

            // A symbol should be uniquely identified by its index in the symbol table
            if (!result.second) continue;
        }
    }

    // Build mapping from section headers to Regions
    std::vector<Region *>::iterator reg_it;
    dyn_hash_map<unsigned, Region *> shToRegion;
    for (reg_it = regions_.begin(); reg_it != regions_.end(); ++reg_it) {
        std::pair<dyn_hash_map<unsigned, Region *>::iterator, bool> result;
        result = shToRegion.insert(std::make_pair((*reg_it)->getRegionNumber(), (*reg_it)));
    }

    for (size_t i = 0;
         i < allRegionHdrsByShndx.size();
            ++i) {
        auto shdr = allRegionHdrsByShndx[i];
        if(!shdr) continue;
        if (shdr->sh_type() != SHT_REL && shdr->sh_type() != SHT_RELA) continue;

        Elf_X_Data reldata = shdr->get_data();
        Elf_X_Rel rel = reldata.get_rel();
        Elf_X_Rela rela = reldata.get_rela();

        Elf_X_Shdr *curSymHdr = allRegionHdrsByShndx[shdr->sh_link()];

        // Apparently, relocation entries may not have associated symbols.

        for (unsigned j = 0; j < (shdr->sh_size() / shdr->sh_entsize()); ++j) {
            // Relocation entry fields - need to be populated

            Offset relOff, addend = 0;
            std::string name;
            unsigned long relType;
            Region::RegionType regType;

            long symbol_index;
            switch (shdr->sh_type()) {
                case SHT_REL:
                    relType = rel.R_TYPE(j);
                    relOff = rel.r_offset(j);
                    symbol_index = rel.R_SYM(j);
                    regType = Region::RT_REL;
                    break;
                case SHT_RELA:
                    relType = rela.R_TYPE(j);
                    relOff = rela.r_offset(j);
                    symbol_index = rela.R_SYM(j);
                    regType = Region::RT_RELA;
                    addend = rela.r_addend(j);
                    break;
                default:
                    continue;
            }

            // Determine which symbol table to use
            Symbol *sym = NULL;
            Offset target = 0;
            // Use dynstr to ensure we've initialized dynsym...
            if (dynstr && curSymHdr && curSymHdr->sh_offset() == dynsym_offset) {
                name = string(&dynstr[dynsym.st_name(symbol_index)]);
                target = dynsym.st_value(symbol_index);
                dyn_hash_map<int, Symbol *>::iterator sym_it;
                sym_it = dynsymByIndex.find(symbol_index);
                if (sym_it != dynsymByIndex.end()) {
                    sym = sym_it->second;
                    if (sym->getType() == Symbol::ST_SECTION) {
                        name = sym->getRegion()->getRegionName().c_str();
                    }
                }
            } else if (strtab && curSymHdr && curSymHdr->sh_offset() == symtab_offset) {
                name = string(&strtab[symtab.st_name(symbol_index)]);
                dyn_hash_map<int, Symbol *>::iterator sym_it;
                sym_it = symtabByIndex.find(symbol_index);
                if (sym_it != symtabByIndex.end()) {
                    sym = sym_it->second;
                    if (sym->getType() == Symbol::ST_SECTION) {
                        name = sym->getRegion()->getRegionName().c_str();
                    }
                }
            }

            Region *region = NULL;
            dyn_hash_map<unsigned, Region *>::iterator shToReg_it;
            shToReg_it = shToRegion.find(i);
            if (shToReg_it != shToRegion.end()) {
                region = shToReg_it->second;
            }

            if (region != NULL) {
                relocationEntry newrel(target, relOff, addend, name, sym, relType, regType);
                region->addRelocationEntry(newrel);
                // relocations are also stored with their targets
                // Need to find target region
                if (sym) {
                    if (shdr->sh_info() != 0) {
                        Region *targetRegion = NULL;
                        shToReg_it = shToRegion.find(shdr->sh_info());
                        if (shToReg_it != shToRegion.end()) {
                            targetRegion = shToReg_it->second;
                        }
                        assert(targetRegion != NULL);
                        targetRegion->addRelocationEntry(newrel);
                    }
                }
            }
        }
    }

    return true;
}

bool Region::isStandardCode() {
    return ((getRegionPermissions() == RP_RX || getRegionPermissions() == RP_RWX) &&
            ((name_ == std::string(".text")) ||
             (name_ == std::string(".init")) ||
             (name_ == std::string(".fini"))));
}

void ObjectELF::setTruncateLinePaths(bool value) {
    truncateLineFilenames = value;
}

bool ObjectELF::getTruncateLinePaths() {
    return truncateLineFilenames;
}

Dyninst::Architecture ObjectELF::getArch() const {
    return elfHdr->getArch();
}

bool ObjectELF::getABIVersion(int &major, int &minor) const {
    if (elfHdr->e_machine() == EM_PPC64 && elfHdr->e_flags() == 0x2) {
        major = elfHdr->e_flags();
        minor = 0;
        return true;
    } else {
        return false;
    }
}

bool ObjectELF::isBigEndianDataEncoding() const {
    return (elfHdr->e_endian() != 0);
}

Offset ObjectELF::getTOCoffset(Offset off) const {
    if (TOC_table_.empty()) return 0;
    Offset baseTOC = TOC_table_.find(0)->second;
    // We only store exceptions to the base TOC, so if we can't find it
    // return the base

    std::map<Offset, Offset>::const_iterator iter = TOC_table_.find(off);
    if (iter == TOC_table_.end()) {
        return baseTOC;
    }
    return iter->second;
}

void ObjectELF::setTOCoffset(Offset off) {
    TOC_table_.clear();
    TOC_table_[0] = off;
}

void ObjectELF::getSegmentsSymReader(vector<SymSegment> &segs) {
    for (unsigned i = 0; i < elfHdr->e_phnum(); ++i) {
        Elf_X_Phdr &phdr = elfHdr->get_phdr(i);

        SymSegment seg;
        seg.file_offset = phdr.p_offset();
        seg.mem_addr = phdr.p_vaddr();
        seg.file_size = phdr.p_filesz();
        seg.mem_size = phdr.p_memsz();
        seg.type = phdr.p_type();
        seg.perms = phdr.p_flags() & 0x7;

        segs.push_back(seg);
    }
}

// ObjectELF::isLoadable
//   True if this object is a loadable executable or library.  This function
//   should produce the same result as the is_loadable() function in elfutils'
//   elfclassify.c
bool ObjectELF::isLoadable() const
{
    return (objType() == ObjectType::Executable || objType() == ObjectType::SharedLib)
		&& hasProgramLoad()
		&& (no_of_sections() == 0 || hasBitsAlloc());
}


// ObjectELF::isOnlyExecutable
//   True if this object can only be an executable.  This function should
//   produce the same result as the is_executable() function in elfutils'
//   elfclassify.c
bool ObjectELF::isOnlyExecutable() const
{

    return isLoadable() && !isOnlySharedLibrary();
}


// ObjectELF::isExecutable
//   True if this object is an executable, but can also be a shared library
//   (use isSharedLibrary to determine).  This function should produce the same
//   result as the is_program() function in elfutils' elfclassify.c with the
//   following exception:
//
//   If the entry point of the object is not the offset of the .text section
//   and is within the text section then this is likely also an executable.
//   This includes libraries that are also executables, but do not use an
//   interpreter like ld.so.  The only eception to this exception this is
//   vdso32.so (soname linux-gate.so.1) which sets the entry point to the
//   LINUX_2.5 version of __kernel_vsyscall which is used to set the AT_SYSINFO
//   auxv value.
bool ObjectELF::isExecutable() const
{
    if (!isLoadable())  {
	return false;
    }  else if (objType() == ObjectType::Executable)  {
	return true;
    }  else if (hasPieFlag())  {
	return true;
    }  else if (interpreter_name())  {
	return true;
    }  else if (hasDtDebug())  {
	return true;
    }  else  {
	auto entry = getEntryAddress();
	auto soname = getSOName();
	const char ldSonamePrefix[] = "ld-linux";
	const auto ldSonamePrefixLen = sizeof(ldSonamePrefix) - 1;
	if (entry == getTextAddr())  {
	    if (soname && strncmp(soname, ldSonamePrefix, ldSonamePrefixLen) == 0)  {
		// Some ld.so objects happen to have their entry point be the
		// beginning of the .txt section.  ld.so on linux are also
		// executables so return true if this exception is found.
		return true;
	    }
	}  else if (entry != getTextAddr() && isText(entry))  {
	    // if entry point is in the .text section, but not the beginning
	    // then this is likely an executable (and library) as the default
	    // linker script sets entry to the beginning of .text or 0 if not
	    // an executable
	    if (!soname || strcmp(soname, "linux-gate.so.1"))  {
		// with the exception of vdso32.so (soname of linux-gete.so.1)
		return true;
	    }
	}
    }

    return false;
}


// ObjectELF::isSharedLibrary
//   True if this object is  a shared library, but could also be an executable
//   (use isExecutable to determine).  This function should produce the same
//   result as the is_library() function in elfutils' elfclassify.c
bool ObjectELF::isSharedLibrary() const
{
    if (!isLoadable())  {
	return false;
    }  else if (objType() != ObjectType::SharedLib)  {
	return false;
    }  else if (!getDynamicAddr())  {
	return false;
    }  else if (hasPieFlag())  {
	return false;
    }  else if (hasDtDebug())  {
	return false;
    }

    return true;
}


// ObjectELF::isOnlySharedLibrary
//   True if this object can only be an shared library.  This function should
//   produce the same result as the is_shared() function in elfutils'
//   elfclassify.c
bool ObjectELF::isOnlySharedLibrary() const
{
    if (!isLoadable())  {
	return false;
    }  else if (objType() == ObjectType::Executable)  {
	return false;
    }  else if (!getDynamicAddr())  {
	return false;
    }  else if (hasPieFlag())  {
	return false;
    }  else if (getSOName())  {
	return true;
    }  else if (interpreter_name())  {
	return false;
    }  else if (hasDtDebug())  {
	return false;
    }

    return true;
}


// ObjectELF::isDebugOnly
//   True if this object only contains debug information for another object.
//   This function should produce the same result as the is_debug_only()
//   function in elfutils' elfclassify.c
bool ObjectELF::isDebugOnly() const
{
    auto type = objType();

    return (type == ObjectType::RelocatableFile || type == ObjectType::Executable
                    || type == ObjectType::SharedLib)
	    && (hasDebugSections() || getSymtabAddr())
	    && !hasBitsAlloc();
}


// ObjectELF::isLinuxKernelModule
//   True if this object is a linux kernel module.  This function should
//   produce the same result as the is_linux_kernel_module() function in
//   elfutils' elfclassify.c
bool ObjectELF::isLinuxKernelModule() const
{
    return objType() == ObjectType::RelocatableFile
            && hasModinfo()
            && hasGnuLinkonceThisModule();
}

// ObjectELF::isUnlinkedObjectFile
//   True if this object is a ".o" file
bool ObjectELF::isUnlinkedObjectFile() const {
  return objType() == ObjectType::RelocatableFile;
}

// ObjectELF::isPositionIndependent
//   True if this object contains position-independent code (PIC)
bool ObjectELF::isPositionIndependent() const {
  return isSharedLibrary() || hasPieFlag() || isUnlinkedObjectFile();
}

bool ObjectELF::hasFrameDebugInfo()
{
   dwarf->frame_dbg();
   if(!dwarf->frameParser()) {
     return false;
   }
   return dwarf->frameParser()->hasFrameDebugInfo();
}

bool ObjectELF::getRegValueAtFrame(Dyninst::Address pc, Dyninst::MachRegister reg,
                                   Dyninst::MachRegisterVal &reg_result,
                                   MemRegReader *reader)
{
   DwarfDyninst::FrameErrors_t frame_error = DwarfDyninst::FE_No_Error;

   dwarf->frame_dbg();
   if(!dwarf->frameParser()) {
     return false;
   }
   return dwarf->frameParser()->getRegValueAtFrame(pc, reg, reg_result, reader, frame_error);

}

bool ObjectELF::parse_attrs(const char *attr_string,
        int attr_string_size,
        const char *attr_section_name,
        std::function<bool(int, int)> parse_attr_int,
        std::function<bool(int, std::string)> parse_attr_string)
{
    if (attr_string_size == 0) {
        return false;
    }

    int curr = 0;
    // The first character is the version of the attributes
    // Currently only version 1, (aka 'A') is recognised
    if (attr_string[curr] != 'A') {
        create_printf("%s[%d]:  Unknown attributes version '%c'(%d) - expecting 'A'\n",
                FILE__, __LINE__, attr_string[curr], attr_string[curr]);
        return false;
    }
    curr++;

    // Parse all attributes in the section
    // The section can contain multiple "attribute sections" stacked together
    // Each "attribute section" contains:
    //     1. A 32-bit integer indicating the size of the current attribute section
    //     2. A null terminated string, indicating the name of the current attribute
    //     3. A series of "attributes". Each "attribute" contains
    //         1) The tag number (1 => file attribute, 2 => section attribute, 3 => symbol attribute)
    //         2) A 32-bit integer indicating the size of the attribute
    //         3) A series of "attribute data". The attribute data is platform dependent

    int section_end = attr_string_size;

    // Parse all attribute sections
    while (curr < section_end) {

        // Get the attribute section size
        int32_t attr_section_size = read_memory_as<int32_t>(&attr_string[curr]);
        if (attr_section_size > section_end) {
            create_printf("%s[%d]:  Bad attribute section length (%d > %d)\n",
                    FILE__, __LINE__, attr_section_size, section_end);
            return false;
        }
        int attr_section_end = curr + attr_section_size;
        curr += sizeof(attr_section_size);
        // The next null-terminated string indicates the name of the current attribute
        const char *curr_attr_section_name = &attr_string[curr];
        if (strcmp(curr_attr_section_name, attr_section_name) != 0) {
            create_printf("%s[%d]:  Unexpected attribute section '%s'\n", FILE__, __LINE__, curr_attr_section_name);
            return false;
        }
        curr += strlen(&attr_string[curr]) + 1;

        // Parse all attributes in the attribute section
        while (curr < attr_section_end) {
            char tag = attr_string[curr];
            curr++;

            if (tag != 1) { // File attribute
                create_printf("%s[%d]:  Unexpected tag %d\n",
                        FILE__, __LINE__, tag);
                return false;
            }

            int32_t attr_size = read_memory_as<int32_t>(&attr_string[curr]);
            if (attr_size > attr_section_end) {
                create_printf("%s[%d]:  Bad attribute length (%d > %d)\n",
                        FILE__, __LINE__, attr_size, attr_section_end);
                return false;
            }
            int attr_end = curr + attr_size - 1;
            curr += sizeof(attr_size);

            // Parse all attribute data in the attribute
            while (curr < attr_end) {
                uint32_t attr_bytes_read = 0;
                uint64_t attr_tag = read_uleb128(static_cast<const unsigned char *>(
                            reinterpret_cast<const void*>(&attr_string[curr])), &attr_bytes_read);
                curr += attr_bytes_read;

                // RISC-V attributes have a string value if the tag number is odd
                // and an integer value if the tag number is even
                if (attr_tag % 2 != 0) {
                    // a string value
                    const char *cstr = &attr_string[curr];
                    std::string sval = std::string(cstr);
                    curr += strlen(cstr) + 1;

                    if (parse_attr_string(attr_tag, sval)) {
                        create_printf("%s[%d]:  unknown attribute (%s)\n",
                                FILE__, __LINE__, cstr);
                    }
                }
                else {
                    // an integer value

                    // The integer values are ULEB128 encoded
                    uint32_t ival_bytes_read = 0;
                    uint64_t ival = read_uleb128(static_cast<const unsigned char *>(
                                reinterpret_cast<const void*>(&attr_string[curr])), &ival_bytes_read);
                    curr += ival_bytes_read;

                    if (parse_attr_int(attr_tag, ival)) {
                        create_printf("%s[%d]:  Unknown attribute (%lu)\n",
                                FILE__, __LINE__, ival);
                    }
                }
            }
            if (curr != attr_end) {
                create_printf("%s[%d]:  Bad attribute data\n", FILE__, __LINE__);
            }
        }
        if (curr != attr_section_end) {
            create_printf("%s[%d]:  Bad attribute\n", FILE__, __LINE__);
        }
    }
    if (curr != section_end) {
        create_printf("%s[%d]:  Bad section\n", FILE__, __LINE__);
    }

    return true;
}

void ObjectELF::get_riscv_extensions() {
    parse_riscv_extensions(riscv_attrs.riscv_extension_string, riscv_attrs.riscv_extensions);
}

// The ISA flags in the ELF header's e_flags.  These are read for every riscv64
// object, whether or not it has a readable .riscv.attributes section.
void ObjectELF::get_riscv_eflags()
{
    unsigned long e_flags = elfHdr->e_flags();
    if (e_flags & EF_RISCV_RVC) {
        riscv_attrs.compressed_extension = true;
    }
    switch (e_flags & EF_RISCV_FLOAT_ABI) {
        case EF_RISCV_FLOAT_ABI_SOFT:
            riscv_attrs.floatABI = RiscvFloatAbiEnum::SOFT;
            break;
        case EF_RISCV_FLOAT_ABI_SINGLE:
            riscv_attrs.floatABI = RiscvFloatAbiEnum::SINGLE;
            break;
        case EF_RISCV_FLOAT_ABI_DOUBLE:
            riscv_attrs.floatABI = RiscvFloatAbiEnum::DOUBLE;
            break;
        case EF_RISCV_FLOAT_ABI_QUAD:
            riscv_attrs.floatABI = RiscvFloatAbiEnum::QUAD;
            break;
        default:
            create_printf("%s[%d]:  Unsupported RISC-V float ABI (%lu)\n", FILE__, __LINE__, e_flags & EF_RISCV_FLOAT_ABI);
            break;
    }
    if (e_flags & EF_RISCV_RVE) {
        riscv_attrs.embedded_abi = true;
    }
    if (e_flags & EF_RISCV_TSO) {
        riscv_attrs.total_store_ordering = true;
    }
}
