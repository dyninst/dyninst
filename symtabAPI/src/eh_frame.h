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

#ifndef SYMTABAPI_SRC_EH_FRAME_H
#define SYMTABAPI_SRC_EH_FRAME_H

#include "dyntypes.h"

#include <dwarf.h>
#include <functional>

namespace Dyninst {

class Elf_X_Shdr;

namespace SymtabAPI {

// The two halves of a DW_EH_PE_* pointer encoding.
constexpr unsigned char DW_EH_PE_application_mask{0x70};
constexpr unsigned char DW_EH_PE_format_mask{0x0f};

// The bits of a DW_CFA_* opcode that hold a primary opcode (DW_CFA_advance_loc,
// DW_CFA_offset, DW_CFA_restore); the other bits hold its operand.
constexpr unsigned char DW_CFA_primary_mask{0xc0};

// The bit of a LEB128 byte that says another byte follows it.
constexpr unsigned char leb128_continuation_bit{0x80};

// The word size, the byte order and the bases that a DW_EH_PE_* encoded value
// is read with.
struct mach_relative_info {
    int word_size;
    unsigned long pc;
    unsigned long text;
    unsigned long data;
    unsigned long func;
    bool big_input;
};

// What a CIE says about how to read the FDEs that refer to it.
struct eh_frame_cie {
    // False for an augmentation string this code cannot read: the encoding of
    // its FDEs' fields is then unknown.
    bool readable{false};
    bool sized_augmentation{false};
    unsigned char address_encoding{DW_EH_PE_absptr};
    unsigned char lsda_encoding{DW_EH_PE_omit};
    bool signal_frame{false};
    // The unit of the DW_CFA_advance_loc operands, in bytes of code.
    Address code_alignment_factor{0};
    // The rules in effect at the start of each of its FDEs.
    const unsigned char *initial_instructions{nullptr};
    const unsigned char *initial_instructions_end{nullptr};
};

// One FDE of .eh_frame. Its address range is [low_pc, low_pc + length).
struct eh_frame_fde {
    Address low_pc{0};
    Address length{0};
    eh_frame_cie cie{};
    // The FDE's augmentation data, which holds the LSDA pointer when the CIE
    // has 'L'. Null when the CIE's augmentation is not sized ('z').
    const unsigned char *augmentation_data{nullptr};
    Address augmentation_data_addr{0};
    // Null when the augmentation data is malformed.
    const unsigned char *instructions{nullptr};
    const unsigned char *instructions_end{nullptr};
};

// Calls on_fde for each FDE of .eh_frame whose address range can be decoded.
// Only an absolute or a pc-relative initial location is decoded: these are the
// encodings that linkers and compilers emit for it, and the bases of the
// others (text, data, function) are not known here. An FDE of a CIE that
// cannot be read is skipped. Returns false when a malformed entry stops the
// walk before the end of the section.
bool walk_eh_frame(const unsigned char e_ident[], mach_relative_info mi, Elf_X_Shdr *eh_frame,
                   std::function<void(eh_frame_fde const &)> const &on_fde);

}
}

#endif
