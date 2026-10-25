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

#include "trampolines/baseTramp-amdgpu.h"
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

// The registers a snippet uses come from the register space, which only hands out registers
// that are dead at the point, so they need no save. SCC is different: the snippet body never
// allocates it, but writes it as a side effect of every SALU add, logical operation and compare,
// and there is no other SCC to use instead. So when SCC is live at the point, it is copied to a
// dead SGPR before the body and written back after it:
//
//   s_cselect_b32 sN, 1, 0     ; sN = SCC
//   <snippet body>
//   s_and_b32     sN, sN, 1    ; SCC = (sN != 0)

namespace {
  // The emitter of the instrumented object's generation, which codegen installed on gen.
  EmitterAmdgpu *emitterOf(codeGen &gen) {
    auto *emitter = dynamic_cast<EmitterAmdgpu *>(gen.emitter());
    assert(emitter && "baseTramp_amdgpu: expected an EmitterAmdgpu");
    return emitter;
  }

  // SCC in the registers of generation `arch`, the one the point's live set is computed in.
  Dyninst::MachRegister scc(Dyninst::Architecture arch) {
    switch (Dyninst::toAmdgpuArch(arch)) {
      case Dyninst::AmdgpuArch::gfx908: return Dyninst::amdgpu_gfx908::src_scc;
      case Dyninst::AmdgpuArch::gfx90a: return Dyninst::amdgpu_gfx90a::src_scc;
      case Dyninst::AmdgpuArch::gfx940: return Dyninst::amdgpu_gfx940::src_scc;
      case Dyninst::AmdgpuArch::gfx950: return Dyninst::amdgpu_gfx950::src_scc;
      case Dyninst::AmdgpuArch::unsupported: break;
    }
    assert(!"baseTramp_amdgpu: not an AMDGPU architecture");
    return Dyninst::InvalidReg;
  }
}

bool baseTramp_amdgpu::generateSaves(codeGen &gen, registerSpace *rs) {
  sccSave_ = Dyninst::Null_Register;

  instPoint *iP = point();
  if (!iP) {
    return true;
  }

  LivenessSet const live = iP->liveRegisters();
  Dyninst::MachRegister const sccReg = scc(live.getABI()->getArchitecture());
  assert(live.getABI()->getIndex(sccReg) >= 0 && "src_scc must be in the AMDGPU liveness register map");
  if (!live.contains(sccReg)) {
    return true;
  }

  sccSave_ = rs->allocateRegister(gen, registerSlot::SGPR, /* numRegs */ 1, /* alignment */ 1);
  assert(sccSave_ != Dyninst::Null_Register && "no free SGPR to preserve the live SCC");

  emitterOf(gen)->emitSccSave(sccSave_, gen);
  return true;
}

bool baseTramp_amdgpu::generateRestores(codeGen &gen, registerSpace *rs) {
  if (sccSave_ == Dyninst::Null_Register) {
    return true;
  }

  emitterOf(gen)->emitSccRestore(sccSave_, gen);
  rs->freeRegister(sccSave_);
  sccSave_ = Dyninst::Null_Register;
  return true;
}
