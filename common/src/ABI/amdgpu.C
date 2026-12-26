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

#include <initializer_list>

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

    // A device function's caller leaves the return address in s[30:31].
    register_set returnAddress(Architecture arch) {
      switch(arch) {
        case Arch_amdgpu_gfx908: return register_set{amdgpu_gfx908::s30, amdgpu_gfx908::s31};
        case Arch_amdgpu_gfx90a: return register_set{amdgpu_gfx90a::s30, amdgpu_gfx90a::s31};
        case Arch_amdgpu_gfx940: return register_set{amdgpu_gfx940::s30, amdgpu_gfx940::s31};
        case Arch_amdgpu_gfx950: return register_set{amdgpu_gfx950::s30, amdgpu_gfx950::s31};
        default: return register_set{};
      }
    }

    // The register categories are the same in every AMDGPU generation.
    constexpr unsigned SGPR = amdgpu_gfx908::SGPR;
    constexpr unsigned VGPR = amdgpu_gfx908::VGPR;
    constexpr unsigned AGPR = amdgpu_gfx908::ACC_VGPR;
    constexpr unsigned TTMP = amdgpu_gfx908::TTMP_SGPR;

    // The register's number within its category (s5 -> 5).
    int number(MachRegister r) { return r.val() & 0xff; }

    bool inRange(MachRegister r, unsigned category, int first, int last) {
      return r.regClass() == category && number(r) >= first && number(r) <= last;
    }

    bool named(MachRegister r, std::initializer_list<char const *> names) {
      for(auto n : names) {
        if(r.name() == n) return true;
      }
      return false;
    }

    // The scratch buffer resource (V#) in s[0:3] is passed to callees only by
    // targets without architected flat scratch (gfx908, gfx90a). From gfx940 on,
    // scratch is addressed through FLAT_SCRATCH.
    bool passesScratchResource(Architecture arch) {
      return arch == Arch_amdgpu_gfx908 || arch == Arch_amdgpu_gfx90a;
    }

    // AGPRs a32-a255 are callee-saved on targets with gfx90a instructions
    // (CSR_AMDGPU_GFX90AInsts); on gfx908 every AGPR is clobbered by a call.
    bool preservesAgprs(Architecture arch) { return arch != Arch_amdgpu_gfx908; }

    // CSR_AMDGPU_VGPRs: v40-v255 in stripes of 8, starting with a preserved one.
    bool isPreservedVgpr(MachRegister r) {
      return r.regClass() == VGPR && number(r) >= 40 && ((number(r) - 40) / 8) % 2 == 0;
    }

    // CSR_AMDGPU_SGPRs: s30-s39 (return address, stack, frame and base pointers
    // and s35-s39), then s48-s55, s64-s71, s80-s87 and s96-s105.
    bool isPreservedSgpr(MachRegister r) {
      return inRange(r, SGPR, 30, 39) || inRange(r, SGPR, 48, 55) || inRange(r, SGPR, 64, 71) ||
             inRange(r, SGPR, 80, 87) || inRange(r, SGPR, 96, 105);
    }
  }

  definition make_amdgpu(Architecture arch) {
    definition d;
    d.function.return_address = returnAddress(arch);
    for(auto r : MachRegister::getAllRegistersForArch(arch)) {
      // Arguments: v0-v31 and s0-s29. s0-s3 hold the scratch resource where it
      // is passed, s4-s15 the implicit arguments (dispatch, queue and implicit
      // argument pointers, dispatch id, workgroup ids, LDS kernel id), and the
      // rest of s4-s29 the 'inreg' arguments. v31 also carries the packed
      // work-item ids.
      bool const isParam = inRange(r, VGPR, 0, 31) || inRange(r, SGPR, 4, 29) ||
                           (passesScratchResource(arch) && inRange(r, SGPR, 0, 3));
      if(isParam) d.function.params.insert(r);

      // Results come back in v0-v31.
      if(inRange(r, VGPR, 0, 31)) d.function.returns.insert(r);

      // Preserved across a call. EXEC and FLAT_SCRATCH are restored by the
      // callee (AMDGPUUsage). The trap temporaries are never written by a
      // device function. M0, VCC and SCC are clobbered on gfx9.
      bool const isPreserved =
          isPreservedSgpr(r) || isPreservedVgpr(r) || r.regClass() == TTMP ||
          (preservesAgprs(arch) && inRange(r, AGPR, 32, 255)) ||
          named(r, {"exec", "exec_lo", "exec_hi", "flat_scratch", "flat_scratch_lo", "flat_scratch_hi"});
      if(isPreserved) d.function.preserved.insert(r);

      // Read by every function and meaningful after it returns: the return
      // address, the stack pointer s32, EXEC, and the scratch base. The frame
      // pointer s33 is callee-saved, not an input.
      bool const isGlobal =
          d.function.return_address.contains(r) || inRange(r, SGPR, 32, 32) ||
          named(r, {"exec", "exec_lo", "exec_hi", "flat_scratch", "flat_scratch_lo", "flat_scratch_hi"}) ||
          (passesScratchResource(arch) && inRange(r, SGPR, 0, 3));
      if(isGlobal) d.function.globals.insert(r);

      d.syscall.params.insert(r);
    }
    return d;
  }

}}
