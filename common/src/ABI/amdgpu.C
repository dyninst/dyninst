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

namespace Dyninst { namespace abi {

  /*
   * AMDGPU
   *
   * No calling convention is modelled. Calls are assumed to preserve every
   * register, and traps to read every register.
   *
   * A device function's caller leaves the return address in s[30:31]
   * (llvm/docs/AMDGPUUsage.rst, "Non-Kernel Functions").
   */
  namespace {
    register_set returnAddress(Architecture arch) {
      switch(arch) {
        case Arch_amdgpu_gfx908: return register_set{amdgpu_gfx908::s30, amdgpu_gfx908::s31};
        case Arch_amdgpu_gfx90a: return register_set{amdgpu_gfx90a::s30, amdgpu_gfx90a::s31};
        case Arch_amdgpu_gfx940: return register_set{amdgpu_gfx940::s30, amdgpu_gfx940::s31};
        case Arch_amdgpu_gfx950: return register_set{amdgpu_gfx950::s30, amdgpu_gfx950::s31};

        // Not AMDGPU: make_amdgpu is not called for these.
        case Arch_none:
        case Arch_x86:
        case Arch_x86_64:
        case Arch_ppc32:
        case Arch_ppc64:
        case Arch_aarch32:
        case Arch_aarch64:
        case Arch_riscv64:
        case Arch_cuda:
        case Arch_intelGen9:
          break;
      }
      return register_set{};
    }
  }

  definition make_amdgpu(Architecture arch) {
    definition d;

    for(auto r : MachRegister::getAllRegistersForArch(arch)) {
      d.function.preserved.insert(r);
      d.syscall.params.insert(r);
    }
    d.function.return_address = returnAddress(arch);

    return d;
  }

}}
