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
#include <algorithm>
#include <vector>
#include <map>
#include <sstream>
#include <atomic>

#include "common/src/stats.h"
#include "dyntypes.h"

#include "symtabAPI/h/Symtab.h"
#include "symtabAPI/h/Function.h"
#include "symtabAPI/h/Symbol.h"

#include "CodeSource.h"
#include "debug_parse.h"

#include "InstructionDecoder.h"
#include "Instruction.h"
#include "Dereference.h"
#include "Register.h"
#include "registers/x86_regs.h"

#include "Object.h"
#include "plt_stubs.h"

using namespace std;
using namespace Dyninst;
using namespace Dyninst::ParseAPI;

typedef std::pair<SymtabAPI::Region *, Offset> RegionOffsetPair;
typedef dyn_c_hash_map<RegionOffsetPair, bool> SeenMap;

static const vector<std::string> skipped_symbols = {
          "_non_rtti_object::`vftable'",
          "bad_cast::`vftable'",
          "exception::`vftable'",
          "bad_typeid::`vftable'" ,
          "sys_errlist",
          "std::_non_rtti_object::`vftable'",
          "std::__non_rtti_object::`vftable'",
          "std::bad_cast::`vftable'",
          "std::exception::`vftable'",
          "std::bad_typeid::`vftable'" };


/** SymtabCodeRegion **/

SymtabCodeRegion::~SymtabCodeRegion()
{

}

SymtabCodeRegion::SymtabCodeRegion(
        SymtabAPI::Symtab * st,
        SymtabAPI::Region * reg) :
    _symtab(st),
    _region(reg)
{
    vector<SymtabAPI::Symbol*> symbols;
    st->getAllSymbols(symbols);
    for (auto sit = symbols.begin(); sit != symbols.end(); ++sit)
        if ( (*sit)->getRegion() == reg && (*sit)->getType() != SymtabAPI::Symbol::ST_FUNCTION && (*sit)->getType() != SymtabAPI::Symbol::ST_INDIRECT) {
	    if ((*sit)->getRegion()->isText()) continue;
            knownData[(*sit)->getOffset()] = (*sit)->getOffset() + (*sit)->getSize();
            parsing_printf("Add known data range [%lx, %lx) from symbol %s\n", (*sit)->getOffset(), (*sit)->getOffset() + (*sit)->getSize(), (*sit)->getMangledName().c_str());
        }
    initRelocOffsets();
}


SymtabCodeRegion::SymtabCodeRegion(
        SymtabAPI::Symtab * st,
        SymtabAPI::Region * reg,
	vector<SymtabAPI::Symbol*> &symbols) :
    _symtab(st),
    _region(reg)
{
    for (auto sit = symbols.begin(); sit != symbols.end(); ++sit)
        if ( (*sit)->getRegion() == reg && (*sit)->getType() != SymtabAPI::Symbol::ST_FUNCTION && (*sit)->getType() != SymtabAPI::Symbol::ST_INDIRECT) {
	    if ((*sit)->getRegion()->isText()) continue;
            knownData[(*sit)->getOffset()] = (*sit)->getOffset() + (*sit)->getSize();
            parsing_printf("Add known data range [%lx, %lx) from symbol %s\n", (*sit)->getOffset(), (*sit)->getOffset() + (*sit)->getSize(), (*sit)->getMangledName().c_str());
        }
    initRelocOffsets();
}

void
SymtabCodeRegion::initRelocOffsets()
{
    // Only unlinked object files (e.g. archive members) contain
    // relocations that have not yet been applied to the section bytes;
    // in linked binaries (including those produced with --emit-relocs)
    // the bytes already hold their final values.
    if(!_symtab->isUnlinkedObjectFile()) return;

    // In ET_REL files r_offset is relative to the start of the section
    // the relocation applies to; rebase it into this region's address
    // space (in practice unlinked sections live at 0, so low() == 0).
    for(auto const& rel : _region->getRelocations())
        _reloc_offsets.push_back(low() + rel.rel_addr());
    std::sort(_reloc_offsets.begin(), _reloc_offsets.end());
}

bool
SymtabCodeRegion::hasUnresolvedRelocs(Address lo, Address hi) const
{
    auto it = std::lower_bound(_reloc_offsets.begin(), _reloc_offsets.end(), lo);
    return it != _reloc_offsets.end() && *it < hi;
}

void
SymtabCodeRegion::names(Address entry, vector<string> & names)
{
    // FIXME SymtabAPI currently doesn't handle ambiguous
    //       functions at the same linear address within
    //       two address spaces. That error is reflected
    //       here.
    SymtabAPI::Function * f = NULL;
    bool found = _symtab->findFuncByEntryOffset(f,entry);
    if(found) {
        // just pretty names?
        names.insert(names.begin(),f->pretty_names_begin(),
		     f->pretty_names_end());
    }
	else {
		cerr << "\t Failed to find name" << endl;
	}
}

bool
SymtabCodeRegion::findCatchBlock(Address addr, Address & catchStart)
{
    if(!contains(addr)) return false;

    // FIXME SymtabAPI doesn't handle per-region catch block
    //       lookups either, so faking it for now.
    SymtabAPI::ExceptionBlock e;
    if(_symtab->findCatchBlock(e,addr)) {
        catchStart = e.catchStart();
        return true;
    }
    return false;
}

bool
SymtabCodeRegion::isValidAddress(const Address addr) const
{
    if(!contains(addr)) return false;

    return isAligned(addr) && (isCode(addr) || isData(addr));
}

void *
SymtabCodeRegion::getPtrToInstruction(const Address addr) const
{
    if(!contains(addr)) return NULL;

    return (void*)((Address)_region->getPtrToRawData() +
                   addr - _region->getMemOffset());
}

void *
SymtabCodeRegion::getPtrToData(const Address addr) const
{
    if(!contains(addr)) return NULL;

    return (void*)((Address)_region->getPtrToRawData() +
                    addr - _region->getMemOffset());
}

unsigned int
SymtabCodeRegion::getAddressWidth() const
{
    return _symtab->getAddressWidth();
}

Architecture
SymtabCodeRegion::getArch() const
{
    return _symtab->getArchitecture();
}

bool
SymtabCodeRegion::isCode(const Address addr) const
{
    if(!contains(addr)) return false;
    map<Address, Address>::const_iterator dit = knownData.upper_bound(addr);
    if (dit != knownData.begin()) {
        --dit;
	if (dit->first <= addr && dit->second > addr) return false;
    }
    // XXX this is the predicate from Symtab::isCode(a) +
    //     the condition by which Symtab::codeRegions_ is filled
    return !_region->isBSS() && 
           (_region->getRegionType() == SymtabAPI::Region::RT_TEXT ||
            _region->getRegionType() == SymtabAPI::Region::RT_TEXTDATA ||
            (_symtab->isDefensiveBinary() && _region->isLoadable()) );
}

bool
SymtabCodeRegion::isData(const Address addr) const
{
    if(!contains(addr)) return false;

    // XXX Symtab::isData(a) tests both RT_DATA (Region::isData(a))
    //     and RT_TEXTDATA. Mimicking that behavior
    return _region->isData() || 
           _region->getRegionType()==SymtabAPI::Region::RT_TEXTDATA;
}

bool
SymtabCodeRegion::isReadOnly(const Address addr) const
{
    if(!contains(addr)) return false;
    if (_region->getRegionName() == ".data.rel.ro") return true;
//    parsing_printf("Region name %s, permission %d\n", _region->getRegionName().c_str(), _region->getRegionPermissions());
    return _region->getRegionPermissions() == SymtabAPI::Region::RP_R ||
           _region->getRegionPermissions() == SymtabAPI::Region::RP_RX;
}

Address
SymtabCodeRegion::offset() const
{
    return _region->getMemOffset();
}

Address
SymtabCodeRegion::length() const
{
    return _region->getDiskSize();
}

/** SymtabCodeSource **/

SymtabCodeSource::~SymtabCodeSource()
{
    _have_stats = false;
    delete stats_parse;
    if(owns_symtab && _symtab)
        SymtabAPI::Symtab::closeSymtab(_symtab);
}

SymtabCodeSource::SymtabCodeSource(SymtabAPI::Symtab * st, 
                                   hint_filt * filt,
                                   bool allLoadedRegions) : 
    _symtab(st),
    owns_symtab(false),
    stats_parse(new ::StatContainer()),
    _have_stats(false)
{
    init_stats();
    init(filt,allLoadedRegions);
}

SymtabCodeSource::SymtabCodeSource(SymtabAPI::Symtab * st) : 
    _symtab(st),
    owns_symtab(false),
    stats_parse(new ::StatContainer()),
    _have_stats(false)
{
    init_stats();
    init(NULL,false);
}

SymtabCodeSource::SymtabCodeSource(const char * file) :
    _symtab(NULL),
    owns_symtab(true),
    stats_parse(new ::StatContainer()),
    _have_stats(false)
{
    init_stats();
    
    bool valid;

    valid = SymtabAPI::Symtab::openFile(_symtab,file);
    if(!valid) {
        fprintf(stderr,"[%s] FATAL: can't create Symtab object for file %s\n",
            FILE__,file);
        _symtab = NULL;
        return;
    }
    init(NULL,false);
}

bool
SymtabCodeSource::init_stats() {
    if ((getenv("DYNINST_STATS_PARSING"))) {
        parsing_printf("[%s] Enabling ParseAPI parsing statistics\n", FILE__);
        // General counts
        stats_parse->add(PARSE_BLOCK_COUNT, CountStat);
        stats_parse->add(PARSE_FUNCTION_COUNT, CountStat);
        
        // Basic block size information
        stats_parse->add(PARSE_BLOCK_SIZE, CountStat);

        // Function return status counts
        stats_parse->add(PARSE_NORETURN_COUNT, CountStat);
        stats_parse->add(PARSE_RETURN_COUNT, CountStat);
        stats_parse->add(PARSE_UNKNOWN_COUNT, CountStat);
        stats_parse->add(PARSE_NORETURN_HEURISTIC, CountStat);

        // Heuristic information
        stats_parse->add(PARSE_JUMPTABLE_COUNT, CountStat);
        stats_parse->add(PARSE_JUMPTABLE_FAIL, CountStat);
        stats_parse->add(PARSE_TAILCALL_COUNT, CountStat);
        stats_parse->add(PARSE_TAILCALL_FAIL, CountStat);

	stats_parse->add(PARSE_JUMPTABLE_TIME, TimerStat);
	stats_parse->add(PARSE_TOTAL_TIME, TimerStat);


        _have_stats = true;
    }

    return _have_stats;
}

void
SymtabCodeSource::print_stats() const {
    
    if (_have_stats) {
        fprintf(stderr, "[%s] Printing ParseAPI statistics\n", FILE__);
        fprintf(stderr, "\t Basic Stats:\n");
        fprintf(stderr, "\t\t Block Count: %ld\n", (*stats_parse)[PARSE_BLOCK_COUNT]->value());
        fprintf(stderr, "\t\t Function Count: %ld\n", (*stats_parse)[PARSE_FUNCTION_COUNT]->value());
        
        long int blockSize = (*stats_parse)[PARSE_BLOCK_SIZE]->value();
        if (blockSize) {
            fprintf(stderr, "\t Basic Block Stats:\n");
            fprintf(stderr, "\t\t Sum of block sizes (in bytes): %ld\n", blockSize);
            fprintf(stderr, "\t\t Average block size (in bytes): %lf\n", (double)blockSize/(double)(*stats_parse)[PARSE_BLOCK_COUNT]->value());
            fprintf(stderr, "\t\t Average blocks per function: %lf\n", 
                    (double)(*stats_parse)[PARSE_BLOCK_COUNT]->value()/(double)(*stats_parse)[PARSE_FUNCTION_COUNT]->value());
        } 
        fprintf(stderr, "\t Function Return Status Stats:\n");
        fprintf(stderr, "\t\t NORETURN Count: %ld", (*stats_parse)[PARSE_NORETURN_COUNT]->value());
        long int noretHeuristicCount = (*stats_parse)[PARSE_NORETURN_HEURISTIC]->value();
        if (noretHeuristicCount) {
            fprintf(stderr, " (Labled based on heuristic: %ld)", noretHeuristicCount);
        }
        fprintf(stderr, "\n");
        fprintf(stderr, "\t\t RETURN Count: %ld\n", (*stats_parse)[PARSE_RETURN_COUNT]->value());
        fprintf(stderr, "\t\t UNKNOWN Count: %ld\n", (*stats_parse)[PARSE_UNKNOWN_COUNT]->value());

        fprintf(stderr, "\t Heuristic Stats:\n");
        fprintf(stderr, "\t\t parseJumpTable attempts: %ld\n", (*stats_parse)[PARSE_JUMPTABLE_COUNT]->value());
        fprintf(stderr, "\t\t parseJumpTable failures: %ld\n", (*stats_parse)[PARSE_JUMPTABLE_FAIL]->value());
        fprintf(stderr, "\t\t isTailCall attempts: %ld\n", (*stats_parse)[PARSE_TAILCALL_COUNT]->value());
        fprintf(stderr, "\t\t isTailCall failures: %ld\n", (*stats_parse)[PARSE_TAILCALL_FAIL]->value());

	fprintf(stderr, "\t Parsing total time: %.2lf\n", (*stats_parse)[PARSE_TOTAL_TIME]->usecs());
	fprintf(stderr, "\t Parsing jump table time: %.2lf\n", (*stats_parse)[PARSE_JUMPTABLE_TIME]->usecs());

    }
}

void
SymtabCodeSource::incrementCounter(const std::string& name) const
{
    if (_have_stats) {
        stats_parse->incrementCounter(name);
    }
}

void 
SymtabCodeSource::addCounter(const std::string& name, int num) const
{
    if (_have_stats) {
        stats_parse->addCounter(name, num);
    }
}

void
SymtabCodeSource::decrementCounter(const std::string& name) const
{
    if (_have_stats) {
        stats_parse->decrementCounter(name);
    }
}

void
SymtabCodeSource::startTimer(const std::string & name) const
{
    if (_have_stats) {
        stats_parse->startTimer(name);
    }
}

void
SymtabCodeSource::stopTimer(const std::string & name) const
{
    if (_have_stats) {
        stats_parse->stopTimer(name);
    }
}

void
SymtabCodeSource::init(hint_filt * filt , bool allLoadedRegions)
{
    // regions (and hints)
    init_regions(filt, allLoadedRegions);

    // external linkage
    init_linkage();

    // Fetch and sort exception blocks
    init_try_blocks();

    // table of contents (only exists for some binary types)
    _table_of_contents = _symtab->getTOCoffset();
}

void 
SymtabCodeSource::init_regions(hint_filt * filt , bool allLoadedRegions)
{
    RegionMap rmap;
    vector<SymtabAPI::Region *> regs;
    vector<SymtabAPI::Region *> dregs;
    vector<SymtabAPI::Symbol*> symbols;
    dyn_mutex reg_lock;

    if ( ! allLoadedRegions ) {
        _symtab->getCodeRegions(regs);
        _symtab->getDataRegions(dregs);
        regs.insert(regs.end(),dregs.begin(),dregs.end());
    }
    else {
        _symtab->getMappedRegions(regs);
    }

    parsing_printf("[%s:%d] processing %lu symtab regions in %s\n",
        FILE__,__LINE__,regs.size(),_symtab->name().c_str());

    _symtab->getAllSymbols(symbols);

#pragma omp parallel for shared(regs,dregs,symbols,reg_lock) schedule(auto)
    for (unsigned int i = 0; i < regs.size(); i++) {
        SymtabAPI::Region *r = regs[i];
        parsing_printf("   %lx %s",r->getMemOffset(),
            r->getRegionName().c_str());
    
        // XXX only TEXT, DATA, TEXTDATA?
        SymtabAPI::Region::RegionType rt = r->getRegionType();
        if(false == allLoadedRegions &&
           rt != SymtabAPI::Region::RT_TEXT &&
           rt != SymtabAPI::Region::RT_DATA &&
           rt != SymtabAPI::Region::RT_TEXTDATA)
        {
            parsing_printf(" [skipped]\n");
            continue;
        }

        if(0 == r->getMemSize()) {
            parsing_printf(" [skipped null region]\n");
            continue;
        }

        parsing_printf("\n");

        CodeRegion * cr = new SymtabCodeRegion(_symtab,r, symbols);
        bool already_present = !rmap.insert(std::make_pair(r, cr));
        if (already_present) {
            parsing_printf("[%s:%d] duplicate region at address %lx\n",
                FILE__,__LINE__,r->getMemOffset());
        }
        {
            dyn_mutex::unique_lock l(reg_lock);
            addRegion(cr);
        }
    }

    // Hints are initialized at the SCS level rather than the SCR level
    // because there is currently no per-Region lookup of functions in
    // SymtabAPI.
    init_hints(rmap,filt);
}

void
SymtabCodeSource::init_hints(RegionMap &rmap, hint_filt * filt)
{
    const vector<SymtabAPI::Function *>& fsyms = _symtab->getAllFunctionsRef();
    SeenMap seen;
    dyn_c_vector<Hint> h;

    parsing_printf("[%s:%d] processing %lu symtab hints\n",FILE__,__LINE__,
        fsyms.size());

    atomic_bool foundEntrySymbol{};
    Address entryOffset = _symtab->getEntryOffset();

#pragma omp parallel for schedule(auto)
    for (unsigned int i = 0; i < fsyms.size(); i++) {
        SymtabAPI::Function *f = fsyms[i];
        vector<SymtabAPI::Symbol*> syms;
        f->getSymbols(syms);
        string fname_s = syms[0]->getPrettyName();
        for (size_t j = 1; j < syms.size(); ++j)
            if (syms[j]->getPrettyName() < fname_s) fname_s = syms[j]->getPrettyName();
        const char *fname = fname_s.c_str();
        if(filt && (*filt)(f)) {
            parsing_printf("[%s:%d}  == filtered hint %s [%lx] ==\n",
                FILE__,__LINE__,fname, f->getOffset());
            continue;
        }

        // Cleaned-up version of a rather ugly series of strcmp's. Is this the
        // right place to do this? Should these symbols not be filtered by the
        // loop above?
        /*Achin added code starts 12/15/2014*/
        if (std::find(skipped_symbols.begin(), skipped_symbols.end(), fname_s) != skipped_symbols.end()) {
          continue;
        }
        /*Achin added code ends*/
        Offset offset = f->getOffset();
        SymtabAPI::Region * sr = f->getRegion();

        bool present = !seen.insert(std::make_pair(RegionOffsetPair(sr, offset), true));

        if (present) {
           parsing_printf("[%s:%d] duplicate function at address %lx: %s\n",
                FILE__,__LINE__, f->getOffset(), fname);
           continue;
        }

        if (!sr) {
            parsing_printf("[%s:%d] missing Region in function at %lx\n",
                FILE__,__LINE__,f->getOffset());
            continue;
        }

        CodeRegion * cr = NULL;

        {
          RegionMap::const_accessor a;
          present = rmap.find(a, sr);
          if (present) cr = a->second;
        }

        if (!present) {
            parsing_printf("[%s:%d] unrecognized Region %lx in function %lx\n",
                FILE__,__LINE__,sr->getMemOffset(),f->getOffset());
            continue;
        }

        if(!cr->isCode(f->getOffset())) {
            parsing_printf("\t<%lx> skipped non-code, region [%lx,%lx)\n",
                           f->getOffset(),
                           sr->getMemOffset(),
                           sr->getMemOffset()+sr->getDiskSize());
        } else {
          if (entryOffset == offset)  {
            foundEntrySymbol = true;
          }

          _hints.push_back(Hint(f->getOffset(), f->getSymbolSize(), cr, fname_s));
          parsing_printf("\t<%lx,%s,[%lx,%lx)>\n",
                         f->getOffset(),
                         fname,
                         cr->offset(),
                         cr->offset()+cr->length());
        }
    }

    if (!foundEntrySymbol && _symtab->isExecutable() &&
        !(filt && filt->filterEntryPoint()))  {
      // add entry point as this object is an executable
      // and no symbol referenced the entry point
      parsing_printf("Adding exectable entry point at %lx\n", entryOffset);
      SymtabAPI::Region *sr = _symtab->findEnclosingRegion(entryOffset);
      if (sr)  {
        CodeRegion *cr = NULL;
        {
          RegionMap::const_accessor a;
          bool found = rmap.find(a, sr);
          if (found)  {
            cr = a->second;
          }
        }

        if (cr)  {
          // Its FDE, if it has one, must not add a second hint.
          seen.insert(std::make_pair(RegionOffsetPair(sr, entryOffset), true));
	  const char startFuncName[] = "_start";
	  // use 0 for function length as length is unknown and value unused
          _hints.push_back(Hint(entryOffset, 0, cr, startFuncName));
          parsing_printf("\t<%lx,%s,[%lx,%lx)>\n",
                         entryOffset,
                         startFuncName,
                         cr->offset(),
                         cr->offset() + cr->length());
        }  else  {
          parsing_printf("[%s:%d] unrecognized Region %lx entry point function %lx\n",
              FILE__, __LINE__, sr->getMemOffset(), entryOffset);
        }
      }  else  {
        parsing_printf("[%s:%d] Symtab Region for entry point function %lx not found\n",
            FILE__, __LINE__, entryOffset);
      }
    }

    // A stripped binary keeps .eh_frame, and each FDE that getEHFrameRanges
    // reports starts a function.  Without these hints, a function that has no
    // symbol is found only when parsing reaches it through a direct call or a
    // jump.  A hint takes the name that parsing gives a function found that
    // way, so a function that was found before keeps its name.
    //
    // Where a code symbol starts, the symbols decide: a function symbol has
    // its hint above or was left out on purpose, and the symbol of a part
    // split off from a function (Symbol::ST_CODE) is not a function entry.
    auto has_code_symbol = [this](Offset start) {
        for (auto const *sym : _symtab->findSymbolByOffset(start)) {
            auto const type{sym->getType()};
            if (type == SymtabAPI::Symbol::ST_FUNCTION || type == SymtabAPI::Symbol::ST_CODE ||
                type == SymtabAPI::Symbol::ST_INDIRECT) {
                return true;
            }
        }
        return false;
    };
    auto is_stub_section = [](SymtabAPI::Region *r) {
        // A linker gives a section of PLT stubs one FDE for all its stubs.
        std::string const &name{r->getRegionName()};
        return name.rfind(".plt", 0) == 0 || name == ".iplt" || name == ".glink";
    };
    if (!(filt && filt->filterEHFrameStart())) {
        for (auto const &range : _symtab->getEHFrameRanges()) {
            Offset const start{range.first};
            SymtabAPI::Region *sr{_symtab->findEnclosingRegion(start)};
            if (sr == nullptr || is_stub_section(sr) || has_code_symbol(start)) {
                continue;
            }
            if (!seen.insert(std::make_pair(RegionOffsetPair(sr, start), true))) {
                continue;
            }
            CodeRegion *cr{nullptr};
            {
                RegionMap::const_accessor a;
                if (rmap.find(a, sr)) {
                    cr = a->second;
                }
            }
            if (cr == nullptr || !cr->isCode(start)) {
                continue;
            }
            std::ostringstream name;
            name << "targ" << std::hex << start;
            _hints.push_back(Hint(start, static_cast<int>(range.second - start), cr, name.str()));
            parsing_printf("\t<%lx,%s,[%lx,%lx)> from .eh_frame\n", start, name.str().c_str(),
                           cr->offset(), cr->offset() + cr->length());
        }
    }

    // The parser creates and finalizes the hint functions in the order of
    // _hints, and finalizing a function can change the boundaries of others.
    // The loop above appends in an order that depends on the thread schedule
    // and on the order of Symtab's function list, which is built from a hash
    // map keyed by the Symbol objects' heap addresses.  Sort the hints by
    // address, then by the file offset of their region (the regions of a
    // relocatable object overlap), then by name.
    std::sort(_hints.begin(), _hints.end(), [](const Hint& a, const Hint& b) {
        if (a._addr != b._addr)
            return a._addr < b._addr;
        const Offset ra{static_cast<SymtabCodeRegion*>(a._reg)->symRegion()->getFileOffset()};
        const Offset rb{static_cast<SymtabCodeRegion*>(b._reg)->symRegion()->getFileOffset()};
        if (ra != rb)
            return ra < rb;
        return a._name < b._name;
    });
}

void
SymtabCodeSource::init_linkage()
{
    vector<SymtabAPI::relocationEntry> fbt;
    vector<SymtabAPI::relocationEntry>::iterator fbtit;

    if(!_symtab->getFuncBindingTable(fbt)){
        parsing_printf("Cannot get function binding table. %s\n", _symtab->file().c_str());
        return;
    }

    for(fbtit = fbt.begin(); fbtit != fbt.end(); ++fbtit){
        //fprintf( stderr, "%lx %s\n", (*fbtit).target_addr(), (*fbtit).name().c_str());
        _linkage[(*fbtit).target_addr()] = (*fbtit).name(); 
    }
    // Other relocation entries used by RISC-V
    if (getArch() == Arch_riscv64) {
        SymtabAPI::Region * relaDyn = NULL;
        if (_symtab->findRegion(relaDyn, ".rela.dyn")) {
            std::vector<SymtabAPI::relocationEntry> &relocs = relaDyn->getRelocations();
            for (auto re_it = relocs.begin(); re_it != relocs.end(); ++re_it) {
                SymtabAPI::relocationEntry &r = *re_it;
                _reladyn_linkage[r.rel_addr()] = std::make_pair(r.addend(), r.target_addr());
            }
        }
        std::vector<SymtabAPI::Symbol *> symbols;
        _symtab->getAllSymbols(symbols);
        for (auto sit = symbols.begin(); sit != symbols.end(); ++sit) {
            if ((*sit)->getType() == SymtabAPI::Symbol::ST_FUNCTION)
            {
                _symtab_linkage[(*sit)->getOffset()] = (*sit)->getMangledName();
            }
        }
    }

    bool is_x86{getArch() == Arch_x86_64 || getArch() == Arch_x86};
    if (!is_x86)  {
        return;
    }

    // Where %ebx points in a 32-bit position independent stub, which names the
    // GOT slot it jumps through only relative to that register.  The symbol is
    // what the ABI defines; DT_PLTGOT gives the same address and survives
    // stripping.  The start of .got is not a substitute: a linker may put
    // other entries ahead of the PLT's part of it.  With neither, the stubs
    // that need %ebx are left unnamed rather than named from a guess.
    Address got_base{ADDRESS_INVALID};
    if (getArch() == Arch_x86)  {
        std::vector<SymtabAPI::Symbol *> gots;
        if (_symtab->findSymbol(gots, "_GLOBAL_OFFSET_TABLE_",
                                SymtabAPI::Symbol::ST_UNKNOWN,
                                SymtabAPI::anyName) && !gots.empty())  {
            got_base = gots[0]->getOffset();
        }  else if (_symtab->getObject()->getPltGotAddr() != 0)  {
            got_base = _symtab->getObject()->getPltGotAddr();
        }
    }

    // Handle 2-PLT style PLT used for Indirect Branch Tracking (IBT) in Intel CET
    SymtabAPI::Region * plt_sec = NULL;
    SymtabAPI::Region * rela_plt = NULL;
    if (_symtab->findRegion(plt_sec, ".plt.sec") &&
        (_symtab->findRegion(rela_plt, ".rela.plt") ||
         _symtab->findRegion(rela_plt, ".rel.plt")))  {
        // Get PLT related relocation entries
        map<Address, string> rel_addr_to_name;
        std::vector<SymtabAPI::relocationEntry> &relocs = rela_plt->getRelocations();
        for (auto re_it = relocs.begin(); re_it != relocs.end(); ++re_it) {
            SymtabAPI::relocationEntry &r = *re_it;
            rel_addr_to_name[r.rel_addr()] = r.name();
        }

        // Each PLT stub is 16 byte long
        const int plt_entry_size = 16;
        // A stub is ENDBR, then the jump through the GOT, then padding.
        const unsigned char* buffer = (const unsigned char*)plt_sec->getPtrToRawData();

        // Scan each PLT stub
        for (size_t off = 0; off < plt_sec->getMemSize(); off += plt_entry_size) {
            Address stub{plt_sec->getMemOffset() + off};
            InstructionAPI::InstructionDecoder dec{buffer + off, plt_entry_size, getArch()};
            Address rel_addr{ADDRESS_INVALID};
            Address pc{stub};
            for (auto i = dec.decode(); i.isValid() && rel_addr == ADDRESS_INVALID; i = dec.decode())  {
                rel_addr = SymtabAPI::plt_stub_got_slot(
                    static_cast<const unsigned char *>(i.ptr()), i.size(), pc, getArch(),
                    got_base);
                pc += i.size();
            }
            if (rel_addr == ADDRESS_INVALID)  {
                continue;
            }

            if (rel_addr_to_name.find(rel_addr) != rel_addr_to_name.end()) {
                Address tar{stub};
                if (rel_addr_to_name[rel_addr] == "") {
                    // Sometimes PLT is used to call function in the same library.
                    // One such case is to perform a call to a ifunc to use CPU dispatch feature
                    char ifunc_name[128];
                    snprintf(ifunc_name, 128, "ifunc%lx", tar);
                    _linkage[tar] = std::string(ifunc_name);
                } else {
                    _linkage[tar] = rel_addr_to_name[rel_addr];
                }
            }
        }
    }

    // .plt.got holds the stubs of functions that also have a GOT entry of
    // their own, so they jump through that slot (a GLOB_DAT relocation) rather
    // than one in .got.plt.  An entry is 8 bytes, or 16 when it starts with
    // ENDBR; either way the jump is in its first 8, which is where a call goes.
    SymtabAPI::Region * plt_got = NULL;
    SymtabAPI::Region * rela_dyn = NULL;
    if (!_symtab->findRegion(plt_got, ".plt.got")) return;
    if (!_symtab->findRegion(rela_dyn, ".rela.dyn") &&
        !_symtab->findRegion(rela_dyn, ".rel.dyn"))  {
        return;
    }

    map<Address, string> rel_addr_to_name;
    std::vector<SymtabAPI::relocationEntry> &relocs = rela_dyn->getRelocations();
    for (auto re_it = relocs.begin(); re_it != relocs.end(); ++re_it) {
        SymtabAPI::relocationEntry &r = *re_it;
        rel_addr_to_name[r.rel_addr()] = r.name();
    }
    const unsigned char* buffer = (const unsigned char*)plt_got->getPtrToRawData(); 
    InstructionAPI::InstructionDecoder dec(buffer,plt_got->getMemSize(), getArch());
    unsigned long decoded = 0;
    while (decoded < plt_got->getMemSize()) {
        InstructionAPI::Instruction i = dec.decode();
        if (!i.isValid())  {
            break;
        }
        Address rel_addr{SymtabAPI::plt_stub_got_slot(
            static_cast<const unsigned char *>(i.ptr()), i.size(),
            plt_got->getMemOffset() + decoded, getArch(), got_base)};
        if (rel_addr != ADDRESS_INVALID &&
            rel_addr_to_name.find(rel_addr) != rel_addr_to_name.end())  {
            Address stub{plt_got->getMemOffset() + decoded - decoded % 8};
            _linkage[stub] = rel_addr_to_name[rel_addr];
        }
        decoded += i.size();
    }
}

void
SymtabCodeSource::init_try_blocks()
{
    vector<SymtabAPI::ExceptionBlock *> exBlks;
    _symtab->getAllExceptions(exBlks);
    for (auto bit = exBlks.begin(); bit != exBlks.end(); ++bit) {
        SymtabAPI::ExceptionBlock* b = *bit;
	try_blocks.push_back(try_block(b->tryStart(), b->tryEnd(), b->catchStart()));
    }
    sort(try_blocks.begin(), try_blocks.end());
    for (size_t i = 1; i < try_blocks.size(); ++i) {
        if (try_blocks[i].tryStart < try_blocks[i-1].tryEnd) {
	    assert(!"WARNING: overlapping try blocks\n");
	}
    }
}

bool
SymtabCodeSource::usesCompressedInstructionFormat() const
{
    return _symtab->getObject()->usesCompressedInstructionFormat();
}

bool
SymtabCodeSource::nonReturning(Address addr)
{
    SymtabAPI::Function * f = NULL;
   
    _symtab->findFuncByEntryOffset(f,addr); 

    if(f) {
      for(auto i = f->mangled_names_begin();
	  i != f->mangled_names_end();
	  ++i)
      {
	if(CodeSource::nonReturning(*i)) return true;
      }
    }
    return false;
}

bool
SymtabCodeSource::nonReturningSyscall(int num)
{
  parsing_printf("Checking non-returning (Symtab) for %d\n", num);
  Architecture arch = getArch();
  switch(arch) {
    case(Arch_x86):
      return non_returning_syscalls_x86.find(num) != non_returning_syscalls_x86.end();
    case(Arch_x86_64):
      return non_returning_syscalls_x86_64.find(num) != non_returning_syscalls_x86_64.end();
    default:
      return false;
  }
}

Address
SymtabCodeSource::baseAddress() const
{
    return _symtab->getBaseOffset();
}

Address
SymtabCodeSource::loadAddress() const
{
    return _symtab->getLoadOffset();
}

Address
SymtabCodeSource::getTOC(Address addr) const
{
    SymtabAPI::Function *func;

    if (_symtab->getContainingFunction(addr, func)) {
        return func->getTOCOffset();
    }
    return _table_of_contents;
}

inline CodeRegion *
SymtabCodeSource::lookup_region(const Address addr) const
{
    CodeRegion * ret = NULL;
    CodeRegion * cache = _lookup_cache.get();

    if(cache && cache->contains(addr))
        ret = cache;
    else {
        set<CodeRegion *> stab;
        int rcnt = findRegions(addr,stab);
    
        assert(rcnt <= 1 || regionsOverlap());

        if(rcnt) {
          ret = *stab.begin();
          _lookup_cache.set(ret);
        } 
    }
    return ret;
}

inline void 
SymtabCodeSource::overlapping_warn(const char * file, unsigned line) const
{
    
    if(regionsOverlap()) {
        parsing_printf("Invocation of routine at %s:%u is ambiguous for "
                       "binaries with overlapping code regions\n",
            file,line);
    }
}

bool
SymtabCodeSource::isValidAddress(const Address addr) const
{
    overlapping_warn(FILE__,__LINE__);

    CodeRegion * cr = lookup_region(addr);
    if(cr)
        return cr->isValidAddress(addr);
    else
        return false;
}

void *
SymtabCodeSource::getPtrToInstruction(const Address addr) const
{
    overlapping_warn(FILE__,__LINE__);

    CodeRegion * cr = lookup_region(addr);
    if(cr)
        return cr->getPtrToInstruction(addr);
    else
        return NULL;
}

void *
SymtabCodeSource::getPtrToData(const Address addr) const
{
    overlapping_warn(FILE__,__LINE__);

    CodeRegion * cr = lookup_region(addr);
    if(cr)
        return cr->getPtrToData(addr);
    else
        return NULL;
}

unsigned int
SymtabCodeSource::getAddressWidth() const
{
    return _symtab->getAddressWidth();
}

Architecture
SymtabCodeSource::getArch() const
{
    return _symtab->getArchitecture();
}

bool
SymtabCodeSource::isCode(const Address addr) const
{
    overlapping_warn(FILE__,__LINE__);

    CodeRegion * cr = lookup_region(addr);

    if(cr)
        return cr->isCode(addr);
    else
        return false;
}

bool
SymtabCodeSource::isData(const Address addr) const
{
    overlapping_warn(FILE__,__LINE__);

    CodeRegion * cr = lookup_region(addr);
    if(cr)
        return cr->isData(addr);
    else
        return false;
}

bool
SymtabCodeSource::isReadOnly(const Address addr) const
{
    overlapping_warn(FILE__,__LINE__);

    CodeRegion * cr = lookup_region(addr);
    if(cr)
        return cr->isReadOnly(addr);
    else
        return false;
}


Address
SymtabCodeSource::offset() const
{
    return _symtab->imageOffset();
}

Address
SymtabCodeSource::length() const
{
    return _symtab->imageLength();
}


void 
SymtabCodeSource::removeRegion(CodeRegion *cr)
{
	CodeSource::removeRegion(cr);
}

// fails and returns false if it can't find a CodeRegion
// to match the SymtabAPI::region
// has to remove the region before modifying the region's size, 
// otherwise the region can't be found
bool
SymtabCodeSource::resizeRegion(SymtabAPI::Region *sr, Address newDiskSize)
{
    // find region
    std::set<CodeRegion*> regions;
    findRegions(sr->getMemOffset(), regions);
    bool found_it = false;
    set<CodeRegion*>::iterator rit = regions.begin();
    for (; rit != regions.end(); rit++) {
    	auto *reg = dynamic_cast<SymtabCodeRegion*>(*rit);
        if (reg && sr == reg->symRegion()) {
            found_it = true;
            break;
        }
    }

    if (!found_it) {
        return false;
    }

    // remove, resize, reinsert
    removeRegion( *rit );
    sr->setDiskSize( newDiskSize );
    addRegion( *rit );
    return true;
}

void
SymtabCodeSource::addNonReturning(std::string func_name)
{
    non_returning_funcs[func_name] = true;
}

bool 
SymtabCodeSource::findCatchBlockByTryRange(Address addr, std::set<Address> & catchStarts) const {
    try_block target(addr, 0, 0);
    catchStarts.clear();
    std::vector<try_block>::const_iterator bit = upper_bound(try_blocks.begin(), try_blocks.end(), target);
    if (bit == try_blocks.begin()) return false;
    --bit;
    if (bit->tryStart <= addr && addr < bit->tryEnd)
        catchStarts.insert(bit->catchStart); 
    return true;
}

