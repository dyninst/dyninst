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

#ifndef SYMTABAPI_SRC_RISCV_EXTENSIONS_H
#define SYMTABAPI_SRC_RISCV_EXTENSIONS_H

#include "dyninst_visibility.h"

#include <map>
#include <string>
#include <utility>

namespace Dyninst {
namespace SymtabAPI {

// Reads the extensions and their versions from a Tag_RISCV_arch string, such
// as "rv64i2p1_m2p0_zic64b1p0", into extensions, keyed by name.  Returns
// false, leaving extensions as it was, when the string is empty or does not
// start with a base ISA.  A token whose version can't be read is reported
// and skipped.
DYNINST_EXPORT bool parse_riscv_extensions(const std::string &arch_string,
                                           std::map<std::string, std::pair<int, int>> &extensions);

}
}

#endif
