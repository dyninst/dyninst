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

#include "IA_aarch64.h"
#include "instructionAPI/h/syscalls.h"
#include "common/src/arch-aarch64.h"
#include "registers/aarch64_regs.h"
#include "parseAPI/src/debug_parse.h"

#include <deque>
#include <iostream>
#include <sstream>
#include <functional>
#include <algorithm>
#include <set>
#include "Register.h"

using namespace Dyninst;
using namespace InstructionAPI;
using namespace Dyninst::ParseAPI;
using namespace Dyninst::InsnAdapter;

IA_aarch64::IA_aarch64(Dyninst::InstructionAPI::InstructionDecoder dec_,
               Address start_, 
	       Dyninst::ParseAPI::CodeObject* o,
	       Dyninst::ParseAPI::CodeRegion* r,
	       Dyninst::InstructionSource *isrc,
	       Dyninst::ParseAPI::Block * curBlk_):
	           IA_IAPI(dec_, start_, o, r, isrc, curBlk_) {
}		   
IA_aarch64::IA_aarch64(const IA_aarch64& rhs): IA_IAPI(rhs) {}

IA_aarch64* IA_aarch64::clone() const {
    return new IA_aarch64(*this);
}

bool IA_aarch64::isFrameSetupInsn(Instruction i) const
{
    if(i.getOperation().getID() == aarch64_op_mov_add_addsub_imm)
    {
	if(i.readsMemory() || i.writesMemory())
	{
	    parsing_printf("%s[%d]: discarding insn %s as stack frame preamble, not a reg-reg move\n", FILE__, __LINE__,
                       i.format().c_str());

	    return false;
	}
	if(i.isRead(stackPtr[_isrc->getArch()]) && i.isWritten(framePtr[_isrc->getArch()]))
	{
	    return true;
	}
    }
    return false;
}

bool IA_aarch64::isNop() const
{
    Instruction ci = curInsn();

    if(ci.getOperation().getID() == aarch64_op_nop_hint)
	return true;

    return false;
}

bool IA_aarch64::isThunk() const 
{
    return false;
}

bool IA_aarch64::savesFP() const
{
    Instruction insn = curInsn();
    RegisterAST::Ptr returnAddrReg(new RegisterAST(aarch64::x30));

    //stp x29, x30, [sp, imm]!
    if(insn.getOperation().getID() == aarch64_op_stp_gen &&
       insn.isRead(framePtr[_isrc->getArch()]) &&
       insn.isRead(returnAddrReg) &&
       insn.isRead(stackPtr[_isrc->getArch()]) &&
       insn.isWritten(stackPtr[_isrc->getArch()]))
        return true;

    return false;
}

bool IA_aarch64::isStackFramePreamble() const
{
    if(!savesFP())
	return false;

    InstructionDecoder tmp(dec);
    if(isFrameSetupInsn(tmp.decode()))
        return true;

    return false;
}

bool IA_aarch64::cleansStack() const
{
    Instruction insn = curInsn();
    RegisterAST::Ptr returnAddrReg(new RegisterAST(aarch64::x30));

    //ldp x29, x30, [sp], imm
    if(insn.getOperation().getID() == aarch64_op_ldp_gen &&
       insn.isWritten(framePtr[_isrc->getArch()]) &&
       insn.isWritten(returnAddrReg) &&
       insn.isRead(stackPtr[_isrc->getArch()]) &&
       insn.isWritten(stackPtr[_isrc->getArch()]))
        return true;

    return false;
}

bool IA_aarch64::sliceReturn(ParseAPI::Block*, Address, ParseAPI::Function *) const
{
    return true;
}

bool IA_aarch64::isReturnAddrSave(Address&) const
{
  return false;
}

bool IA_aarch64::isReturn(Dyninst::ParseAPI::Function *, Dyninst::ParseAPI::Block*) const
{
    return curInsn().isReturn();
}

bool IA_aarch64::isFakeCall() const
{
    return false;
}

bool IA_aarch64::isIATcall(std::string &) const
{
    return false;
}

bool IA_aarch64::isLinkerStub() const
{
  // Disabling this code because it ends with an
    // incorrect CFG.
    return false;
}

bool IA_aarch64::isNopJump() const
{
    return false;
}
