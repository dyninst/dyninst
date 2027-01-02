/*
 * See the dyninst/COPYRIGHT file for copyright information.
 *
 * We provide the Paradyn Tools (below described as "Paradyn")
 * on an AS IS basis, and do not warrant its validity or performance.
 * We reserve the right to update, modify, or discontinue this
 * software at any time.  We shall have no obligation to supply such
 * updates or modifications or any other modifications to the software.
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

#ifndef DYNINSTAPI_AMDGPU_KERNEL_META_H
#define DYNINSTAPI_AMDGPU_KERNEL_META_H

#include "AmdgpuKernelDescriptor.h"
#include "dyntypes.h"

#include <cstdint>
#include <string>

namespace Dyninst { namespace DyninstAPI {

// The kernel descriptor of one AMDGPU kernel, read once from the kernel's "<name>.kd" symbol
// and cached on the mapped_object that holds it (mapped_object::getAmdgpuKernelMeta).
// Instrumentation changes the descriptor here, in memory; mapped_object::flushAmdgpuKernelMeta
// writes every changed descriptor back once, when the binary is written.
// A device function has no descriptor, so it has no KernelMeta.
struct KernelMeta {
  std::string name;              // the kernel's mangled name, without ".kd"
  Dyninst::Address kdAddr;       // address of the ".kd" object
  AmdgpuKernelDescriptor kd;     // the descriptor, with any changes made so far

  // The kernarg segment size before instrumentation changed it. Instrumentation adds a slot
  // for its own data after the kernel's arguments, so kd.getKernargSize() grows; the entry
  // prologue needs the original size to find that slot.
  uint32_t originalKernargSize;

  bool dirty = false;            // kd changed since it was read: write it back

  KernelMeta(std::string const &n, Dyninst::Address addr, uint8_t *bytes, size_t size,
             unsigned amdgpuMach)
      : name(n), kdAddr(addr), kd(bytes, size, amdgpuMach),
        originalKernargSize(kd.getKernargSize()) {}
};

}}

#endif
