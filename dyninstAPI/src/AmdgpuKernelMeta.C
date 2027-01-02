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

#include "AmdgpuKernelMeta.h"
#include "addressSpace.h"
#include "debug.h"
#include "mapped_object.h"

#include "Architecture.h"
#include "external/amdgpu/AMDGPUEFlags.h"
#include "external/amdgpu/AMDHSAKernelDescriptor.h"

using Dyninst::DyninstAPI::KernelMeta;

namespace {

// The ELF machine the kernel descriptor is read as. An Architecture stands for a family of
// machines (Arch_amdgpu_gfx940 for gfx940, gfx941 and gfx942); every machine in a family reads a
// descriptor the same way, so one machine of each stands for the family.
unsigned amdgpuMachOf(Dyninst::Architecture arch) {
  switch (Dyninst::toAmdgpuArch(arch)) {
  case Dyninst::AmdgpuArch::gfx908: return EF_AMDGPU_MACH_AMDGCN_GFX908;
  case Dyninst::AmdgpuArch::gfx90a: return EF_AMDGPU_MACH_AMDGCN_GFX90A;
  case Dyninst::AmdgpuArch::gfx940: return EF_AMDGPU_MACH_AMDGCN_GFX942;
  case Dyninst::AmdgpuArch::gfx950: return EF_AMDGPU_MACH_AMDGCN_GFX950;
  case Dyninst::AmdgpuArch::unsupported: break;
  }
  assert(!"amdgpuMachOf: not an AMDGPU architecture");
  return EF_AMDGPU_MACH_NONE;
}

}

KernelMeta *mapped_object::getAmdgpuKernelMeta(std::string const &kernelName) {
  auto const found = amdgpuKernelMeta_.find(kernelName);
  if (found != amdgpuKernelMeta_.end())
    return found->second.get();

  std::unique_ptr<KernelMeta> &meta = amdgpuKernelMeta_[kernelName];

  // A kernel has a descriptor object "<kernel>.kd"; a device function has none.
  int_symbol kdSymbol;
  if (!getSymbolInfo(kernelName + ".kd", kdSymbol))
    return nullptr;

  llvm::amdhsa::kernel_descriptor_t rawKd;
  if (!proc()->readDataSpace(reinterpret_cast<void const *>(kdSymbol.getAddr()), sizeof rawKd,
                             &rawKd, true)) {
    inst_printf("Unable to read kernel descriptor for %s\n", kernelName.c_str());
    assert(!"getAmdgpuKernelMeta: reading a kernel descriptor failed");
    return nullptr;
  }

  meta.reset(new KernelMeta(kernelName, kdSymbol.getAddr(), reinterpret_cast<uint8_t *>(&rawKd),
                            sizeof rawKd, amdgpuMachOf(parse_img()->getObject()->getArchitecture())));
  return meta.get();
}

void mapped_object::flushAmdgpuKernelMeta() {
  for (auto &entry : amdgpuKernelMeta_) {
    KernelMeta *meta = entry.second.get();
    if (!meta || !meta->dirty)
      continue;

    llvm::amdhsa::kernel_descriptor_t rawKd;
    meta->kd.writeToMemory(reinterpret_cast<uint8_t *>(&rawKd));
    if (!proc()->writeDataSpace(reinterpret_cast<void *>(meta->kdAddr), sizeof rawKd, &rawKd)) {
      inst_printf("Unable to write kernel descriptor for %s\n", meta->name.c_str());
      assert(!"flushAmdgpuKernelMeta: writing a kernel descriptor failed");
    }
    meta->dirty = false;
  }
}
