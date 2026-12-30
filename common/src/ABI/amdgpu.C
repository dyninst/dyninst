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

#include "ABI/definitions.h"
#include "registers/AMDGPU/amdgpu_gfx908_regs.h"
#include "registers/AMDGPU/amdgpu_gfx90a_regs.h"
#include "registers/AMDGPU/amdgpu_gfx940_regs.h"
#include "registers/AMDGPU/amdgpu_gfx950_regs.h"

#include <cassert>

namespace Dyninst { namespace abi {

  /*
   * AMDGPU
   *
   * The function convention is the one LLVM uses for calls between device
   * functions (CallingConv::C), from
   *
   *   llvm/lib/Target/AMDGPU/AMDGPUCallingConv.td
   *     CC_AMDGPU_Func, RetCC_AMDGPU_Func, CSR_AMDGPU, CSR_AMDGPU_GFX90AInsts
   *   llvm/lib/Target/AMDGPU/AMDGPUArgumentUsageInfo.cpp
   *     AMDGPUFunctionArgInfo::fixedABILayout (the implicit arguments)
   *   llvm/docs/AMDGPUUsage.rst, "Non-Kernel Functions"
   *
   * A kernel is never called, and its exit (s_endpgm) reads nothing, so it
   * needs no convention here.
   *
   * Traps are not modelled: a trap is assumed to read every register.
   */

  namespace {

    // The registers of one generation that the convention names, as the
    // i-constants of its register table. Within a generation s0-s101, v0-v255,
    // acc0-acc255 and ttmp0-ttmp15 have consecutive values, so a range of
    // registers is a range of values.
    struct Registers {
      signed int s0, s3, s4, s29, s30, s31, s32, s39, s48, s55, s64, s71, s80, s87, s96, s101;
      signed int v0, v31, v40, v255;
      signed int acc32, acc255;
      signed int ttmp0, ttmp15;
      signed int exec_lo, exec_hi, flat_scratch_lo, flat_scratch_hi;
    };

#define DYNINST_AMDGPU_CONVENTION_REGISTERS(NS)                                              \
  Registers{NS::is0,  NS::is3,  NS::is4,  NS::is29, NS::is30, NS::is31, NS::is32,            \
            NS::is39, NS::is48, NS::is55, NS::is64, NS::is71, NS::is80, NS::is87,            \
            NS::is96, NS::is101, NS::iv0, NS::iv31, NS::iv40, NS::iv255,                     \
            NS::iacc32, NS::iacc255, NS::ittmp0, NS::ittmp15,                                \
            NS::iexec_lo, NS::iexec_hi, NS::iflat_scratch_lo, NS::iflat_scratch_hi}

    Registers registersOf(Architecture arch) {
      switch(toAmdgpuArch(arch)) {
        case AmdgpuArch::gfx908: return DYNINST_AMDGPU_CONVENTION_REGISTERS(amdgpu_gfx908);
        case AmdgpuArch::gfx90a: return DYNINST_AMDGPU_CONVENTION_REGISTERS(amdgpu_gfx90a);
        case AmdgpuArch::gfx940: return DYNINST_AMDGPU_CONVENTION_REGISTERS(amdgpu_gfx940);
        case AmdgpuArch::gfx950: return DYNINST_AMDGPU_CONVENTION_REGISTERS(amdgpu_gfx950);
        case AmdgpuArch::unsupported: break;
      }
      assert(!"abi::make_amdgpu: not an AMDGPU architecture");
      return Registers{};
    }

#undef DYNINST_AMDGPU_CONVENTION_REGISTERS

    bool between(MachRegister reg, signed int first, signed int last) {
      return reg.val() >= first && reg.val() <= last;
    }

    // The scratch buffer resource (V#) in s[0:3] is passed to callees only by
    // targets without architected flat scratch (gfx908, gfx90a). From gfx940 on,
    // scratch is addressed through FLAT_SCRATCH.
    bool passesScratchResource(Architecture arch) {
      switch(toAmdgpuArch(arch)) {
        case AmdgpuArch::gfx908:
        case AmdgpuArch::gfx90a: return true;
        case AmdgpuArch::gfx940:
        case AmdgpuArch::gfx950:
        case AmdgpuArch::unsupported: return false;
      }
      return false;
    }

    // AGPRs a32-a255 are callee-saved on targets with gfx90a instructions
    // (CSR_AMDGPU_GFX90AInsts); on gfx908 every AGPR is clobbered by a call.
    bool preservesAgprs(Architecture arch) {
      switch(toAmdgpuArch(arch)) {
        case AmdgpuArch::gfx908: return false;
        case AmdgpuArch::gfx90a:
        case AmdgpuArch::gfx940:
        case AmdgpuArch::gfx950: return true;
        case AmdgpuArch::unsupported: return false;
      }
      return false;
    }

    // CSR_AMDGPU_VGPRs: v40-v255 in stripes of 8, starting with a preserved one.
    bool isPreservedVgpr(MachRegister reg, Registers const &amdgpu_arch_regs) {
      return between(reg, amdgpu_arch_regs.v40, amdgpu_arch_regs.v255) &&
             ((reg.val() - amdgpu_arch_regs.v40) / 8) % 2 == 0;
    }

    // CSR_AMDGPU_SGPRs: s30-s39 (return address, stack, frame and base pointers
    // and s35-s39), then s48-s55, s64-s71, s80-s87 and s96-s105. gfx9 has
    // s0-s101 (s102 and s103 are VCC), so the last stripe ends at s101.
    bool isPreservedSgpr(MachRegister reg, Registers const &amdgpu_arch_regs) {
      return between(reg, amdgpu_arch_regs.s30, amdgpu_arch_regs.s39) ||
             between(reg, amdgpu_arch_regs.s48, amdgpu_arch_regs.s55) ||
             between(reg, amdgpu_arch_regs.s64, amdgpu_arch_regs.s71) ||
             between(reg, amdgpu_arch_regs.s80, amdgpu_arch_regs.s87) ||
             between(reg, amdgpu_arch_regs.s96, amdgpu_arch_regs.s101);
    }

    bool isExecOrFlatScratch(MachRegister reg, Registers const &amdgpu_arch_regs) {
      return reg.val() == amdgpu_arch_regs.exec_lo || reg.val() == amdgpu_arch_regs.exec_hi ||
             reg.val() == amdgpu_arch_regs.flat_scratch_lo ||
             reg.val() == amdgpu_arch_regs.flat_scratch_hi;
    }
  }

  definition make_amdgpu(Architecture arch) {
    definition d;
    Registers const amdgpu_arch_regs = registersOf(arch);
    d.function.return_address =
        register_set{MachRegister(amdgpu_arch_regs.s30), MachRegister(amdgpu_arch_regs.s31)};
    for(auto reg : MachRegister::getAllRegistersForArch(arch)) {
      // Arguments: v0-v31 and s0-s29. s0-s3 hold the scratch resource where it
      // is passed, s4-s15 the implicit arguments (dispatch, queue and implicit
      // argument pointers, dispatch id, workgroup ids, LDS kernel id), and the
      // rest of s4-s29 the 'inreg' arguments. v31 also carries the packed
      // work-item ids.
      bool const isParam =
          between(reg, amdgpu_arch_regs.v0, amdgpu_arch_regs.v31) ||
          between(reg, amdgpu_arch_regs.s4, amdgpu_arch_regs.s29) ||
          (passesScratchResource(arch) && between(reg, amdgpu_arch_regs.s0, amdgpu_arch_regs.s3));
      if(isParam) d.function.params.insert(reg);

      // Results come back in v0-v31.
      if(between(reg, amdgpu_arch_regs.v0, amdgpu_arch_regs.v31)) d.function.returns.insert(reg);

      // Preserved across a call. EXEC and FLAT_SCRATCH are restored by the
      // callee (AMDGPUUsage). The trap temporaries are never written by a
      // device function. M0, VCC and SCC are clobbered on gfx9.
      bool const isPreserved =
          isPreservedSgpr(reg, amdgpu_arch_regs) || isPreservedVgpr(reg, amdgpu_arch_regs) ||
          between(reg, amdgpu_arch_regs.ttmp0, amdgpu_arch_regs.ttmp15) ||
          (preservesAgprs(arch) && between(reg, amdgpu_arch_regs.acc32, amdgpu_arch_regs.acc255)) ||
          isExecOrFlatScratch(reg, amdgpu_arch_regs);
      if(isPreserved) d.function.preserved.insert(reg);

      // Read by every function and meaningful after it returns: the return
      // address, the stack pointer s32, EXEC, and the scratch base. The frame
      // pointer s33 is callee-saved, not an input.
      bool const isGlobal = d.function.return_address.contains(reg) ||
                            reg.val() == amdgpu_arch_regs.s32 ||
                            isExecOrFlatScratch(reg, amdgpu_arch_regs) ||
                            (passesScratchResource(arch) &&
                             between(reg, amdgpu_arch_regs.s0, amdgpu_arch_regs.s3));
      if(isGlobal) d.function.globals.insert(reg);

      d.syscall.params.insert(reg);
    }
    return d;
  }

}}
