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

#include "AmdgpuTraceData.h"
#include "codegen/codegen.h"
#include "codegen/emitters/amdgpu/emit-amdgpu.h"
#include "patching/instPoint.h"
#include "registerSpace/registerSpace.h"
#include "registers/AMDGPU/amdgpu_gfx908_regs.h"
#include "registers/AMDGPU/amdgpu_gfx90a_regs.h"
#include "registers/AMDGPU/amdgpu_gfx940_regs.h"
#include "registers/AMDGPU/amdgpu_gfx950_regs.h"
#include "registers/abi.h"
#include "registers/abstract_regs.h"

#include <iomanip>
#include <sstream>

// Is r, a 32-bit register of generation NS, an SGPR or one of the exec and vcc halves?
#define DYNINST_AMDGPU_IS_SCALAR32(NS, r)                                                           \
  ((r).regClass() == static_cast<unsigned>(NS::SGPR) || (r) == NS::exec_lo || (r) == NS::exec_hi || \
   (r) == NS::vcc_lo || (r) == NS::vcc_hi)

namespace Dyninst { namespace DyninstAPI {

namespace {
  // SOP1 operand code of M0.
  constexpr uint32_t m0Operand = 124;

  // M0 in the registers of generation `arch`, the one the point's live set is computed in.
  Dyninst::MachRegister m0(Dyninst::Architecture arch) {
    switch (Dyninst::toAmdgpuArch(arch)) {
      case Dyninst::AmdgpuArch::gfx908: return Dyninst::amdgpu_gfx908::m0;
      case Dyninst::AmdgpuArch::gfx90a: return Dyninst::amdgpu_gfx90a::m0;
      case Dyninst::AmdgpuArch::gfx940: return Dyninst::amdgpu_gfx940::m0;
      case Dyninst::AmdgpuArch::gfx950: return Dyninst::amdgpu_gfx950::m0;
      case Dyninst::AmdgpuArch::unsupported: break;
    }
    assert(!"AmdgpuTraceData: not an AMDGPU architecture");
    return Dyninst::InvalidReg;
  }

  bool isM0Live(codeGen &gen) {
    instPoint *point = gen.point();
    if (!point) {
      return true;
    }
    LivenessSet const live = point->liveRegisters();
    Dyninst::MachRegister const m0Reg = m0(live.getABI()->getArchitecture());
    assert(live.getABI()->getIndex(m0Reg) >= 0 && "m0 must be in the AMDGPU liveness register map");
    return live.contains(m0Reg);
  }
}

bool AmdgpuTraceDataAST::isTraceableRegister(Dyninst::MachRegister reg) {
  if (reg.size() != 4) {
    return false;
  }
  switch (Dyninst::toAmdgpuArch(reg.getArchitecture())) {
    case Dyninst::AmdgpuArch::gfx908: return DYNINST_AMDGPU_IS_SCALAR32(Dyninst::amdgpu_gfx908, reg);
    case Dyninst::AmdgpuArch::gfx90a: return DYNINST_AMDGPU_IS_SCALAR32(Dyninst::amdgpu_gfx90a, reg);
    case Dyninst::AmdgpuArch::gfx940: return DYNINST_AMDGPU_IS_SCALAR32(Dyninst::amdgpu_gfx940, reg);
    case Dyninst::AmdgpuArch::gfx950: return DYNINST_AMDGPU_IS_SCALAR32(Dyninst::amdgpu_gfx950, reg);
    case Dyninst::AmdgpuArch::unsupported: return false;
  }
  return false;
}

#undef DYNINST_AMDGPU_IS_SCALAR32

std::string AmdgpuTraceDataAST::format(std::string indent) {
  std::stringstream ret;
  ret << indent << "AmdgpuTraceData/" << std::hex << this << "(";
  if (source_ == Dyninst::Null_Register) {
    ret << "0x" << value_;
  } else {
    ret << "operand " << std::dec << source_;
  }
  ret << ")\n";
  return ret.str();
}

// s_ttracedata takes its value from M0, so M0 is overwritten. Where the program's M0 is
// live, it is kept in a free SGPR and restored afterwards:
//
//   s_mov_b32 sN, m0            ; only if M0 is live
//   s_mov_b32 m0, <value>
//   s_ttracedata
//   s_mov_b32 m0, sN            ; only if M0 is live
bool AmdgpuTraceDataAST::generateCode_phase2(codeGen &gen, Dyninst::Address &retAddr,
                                             Dyninst::Register &retReg) {
  retAddr = Dyninst::ADDR_NULL;
  retReg = Dyninst::Null_Register;

  // The emitter of the instrumented object's generation, which codegen installed on gen.
  auto *emitter = dynamic_cast<EmitterAmdgpu *>(gen.emitter());
  assert(emitter && "AmdgpuTraceData: expected an EmitterAmdgpu");

  Dyninst::Register saved = Dyninst::Null_Register;
  if (isM0Live(gen)) {
    saved = gen.rs()->allocateRegister(gen, registerSlot::SGPR, /* numRegs */ 1, /* alignment */ 1);
    assert(saved != Dyninst::Null_Register && "no free SGPR to preserve the live M0");
    emitter->emitMoveRegToReg(m0Operand, saved, gen);
  }

  if (source_ == Dyninst::Null_Register) {
    emitter->emitMovLiteral(m0Operand, value_, gen);
  } else {
    emitter->emitMoveRegToReg(source_, m0Operand, gen);
  }
  emitter->emitTTraceData(gen);

  if (saved != Dyninst::Null_Register) {
    emitter->emitMoveRegToReg(saved, m0Operand, gen);
    gen.rs()->freeRegister(saved);
  }

  decUseCount(gen);
  return true;
}

}}
