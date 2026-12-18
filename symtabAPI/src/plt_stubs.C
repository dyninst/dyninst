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

#include "plt_stubs.h"

#include "Dereference.h"
#include "Expression.h"
#include "Instruction.h"
#include "InstructionCategories.h"
#include "InstructionDecoder.h"
#include "Operand.h"
#include "Register.h"
#include "Result.h"
#include "entryIDs.h"
#include "registers/MachRegister.h"
#include "registers/x86_regs.h"

#include <vector>

namespace ia = Dyninst::InstructionAPI;

namespace Dyninst {
namespace SymtabAPI {

namespace {

// The value of e with reg set to value, or ADDRESS_INVALID.
Address eval_with(ia::Expression::Ptr e, ia::Expression &reg, Address value)
{
    e->bind(&reg, ia::Result(ia::u64, value));
    ia::Result r{e->eval()};
    if (!r.defined)  {
        return ADDRESS_INVALID;
    }
    return r.convert<Address>();
}

Address aarch64_got_slot(const unsigned char *buf, std::size_t len, Address addr)
{
    ia::InstructionDecoder dec{buf, len, Arch_aarch64};
    ia::Instruction adrp{dec.decode()};
    if (!adrp.isValid() || adrp.getOperation().getID() != aarch64_op_adrp)  {
        return ADDRESS_INVALID;
    }
    ia::Instruction ldr{dec.decode()};
    if (!ldr.isValid() || ldr.getOperation().getID() != aarch64_op_ldr_imm_gen)  {
        return ADDRESS_INVALID;
    }

    std::vector<ia::Operand> adrp_ops{adrp.getExplicitOperands()};
    std::vector<ia::Operand> ldr_ops{ldr.getExplicitOperands()};
    if (adrp_ops.size() != 2 || ldr_ops.size() != 2)  {
        return ADDRESS_INVALID;
    }
    auto base = boost::dynamic_pointer_cast<ia::RegisterAST>(adrp_ops[0].getValue());
    auto slot = boost::dynamic_pointer_cast<ia::Dereference>(ldr_ops[1].getValue());
    if (!base || !slot)  {
        return ADDRESS_INVALID;
    }

    // adrp gives the page of pc plus its immediate.  InstructionAPI leaves out
    // the rounding down to the page, so give it the page as the pc.
    ia::RegisterAST pc{MachRegister::getPC(Arch_aarch64)};
    Address page{eval_with(adrp_ops[1].getValue(), pc, addr & ~Address{0xfff})};
    if (page == ADDRESS_INVALID)  {
        return ADDRESS_INVALID;
    }
    // The ldr must load through the register adrp set; if it does not, the
    // address stays undefined.
    return eval_with(slot->getSubexpressions().front(), *base, page);
}

Address x86_got_slot(const unsigned char *buf, std::size_t len, Address addr,
                     Architecture arch, Address got_base)
{
    ia::InstructionDecoder dec{buf, len, arch};
    ia::Instruction jmp{dec.decode()};
    if (!jmp.isValid() || jmp.getCategory() != ia::c_BranchInsn)  {
        return ADDRESS_INVALID;
    }
    auto slot = boost::dynamic_pointer_cast<ia::Dereference>(jmp.getControlFlowTarget());
    if (!slot)  {
        return ADDRESS_INVALID;
    }
    ia::Expression::Ptr slot_addr{slot->getSubexpressions().front()};

    // A PC-relative operand counts from the next instruction.
    ia::RegisterAST pc{MachRegister::getPC(arch)};
    slot_addr->bind(&pc, ia::Result(ia::s64, addr + jmp.size()));
    if (arch == Arch_x86 && got_base != ADDRESS_INVALID)  {
        ia::RegisterAST ebx{x86::ebx};
        slot_addr->bind(&ebx, ia::Result(ia::s64, got_base));
    }
    ia::Result value{slot_addr->eval()};
    if (!value.defined)  {
        return ADDRESS_INVALID;
    }
    auto a = value.convert<Address>();
    // The operands are evaluated as 64-bit values; a 32-bit object's
    // addresses are the low 32 bits.
    return arch == Arch_x86 ? (a & 0xffffffff) : a;
}

}

Address plt_stub_got_slot(const unsigned char *buf, std::size_t len, Address addr,
                          Architecture arch, Address got_base)
{
    switch (arch)  {
        case Arch_aarch64:
            return aarch64_got_slot(buf, len, addr);
        case Arch_x86:
        case Arch_x86_64:
            return x86_got_slot(buf, len, addr, arch, got_base);
        default:
            return ADDRESS_INVALID;
    }
}

}
}
