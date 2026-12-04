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

#include "riscv_extensions.h"

#include "debug.h"
#include "dyntypes.h"

#include <cctype>
#include <cstddef>
#include <cstring>

namespace Dyninst {
namespace SymtabAPI {

namespace {

// Reads a version number from Tag_RISCV_arch: digits only, and at most
// nine of them, so that it always fits in an int.
bool riscv_version_number(const std::string &s, size_t beg, size_t end, int &out)
{
    if (end <= beg || end - beg > 9)  {
        return false;
    }
    int n{0};
    for (size_t k{beg}; k < end; k++)  {
        if (!isdigit((unsigned char) s[k]))  {
            return false;
        }
        n = n * 10 + (s[k] - '0');
    }
    out = n;
    return true;
}

}

// Tag_RISCV_arch is the base ISA and then each extension, separated by '_',
// each with its version: "rv64i2p1_m2p0_zic64b1p0".  A name can contain
// digits (zic64b, zvl128b) but never ends in one, so a version is the
// trailing <major>p<minor> of its token.
bool parse_riscv_extensions(const std::string &arch_string,
                            std::map<std::string, std::pair<int, int>> &extensions)
{
    if (arch_string.empty())  {
        create_printf("%s[%d]:  Tag_RISCV_arch is empty\n", FILE__, __LINE__);
        return false;
    }
    if ((arch_string.rfind("rv32i", 0) != 0) &&
        (arch_string.rfind("rv64i", 0) != 0) &&
        (arch_string.rfind("rv128i", 0) != 0) &&
        (arch_string.rfind("rv32e", 0) != 0))  {
        create_printf("%s[%d]:  Corrupted base extension: should be one of rv32i, rv64i, rv128i, rv32e\n", FILE__, __LINE__);
        return false;
    }
    size_t beg{0};
    while (beg <= arch_string.size())  {
        size_t end{arch_string.find('_', beg)};
        if (end == std::string::npos)  {
            end = arch_string.size();
        }

        // The minor version is the digits at the end, the major version the
        // digits before the 'p' ahead of them, and the name the rest.
        size_t minor_beg{end};
        while (minor_beg > beg && isdigit((unsigned char) arch_string[minor_beg - 1]))  {
            minor_beg--;
        }
        size_t major_beg{minor_beg};
        int major_num{0};
        int minor_num{0};
        bool ok{minor_beg > beg && arch_string[minor_beg - 1] == 'p'};
        if (ok)  {
            major_beg = minor_beg - 1;
            while (major_beg > beg && isdigit((unsigned char) arch_string[major_beg - 1]))  {
                major_beg--;
            }
            ok = major_beg > beg &&
                 riscv_version_number(arch_string, major_beg, minor_beg - 1, major_num) &&
                 riscv_version_number(arch_string, minor_beg, end, minor_num);
        }
        if (ok)  {
            extensions[arch_string.substr(beg, major_beg - beg)] =
                std::make_pair(major_num, minor_num);
        }  else  {
            create_printf("%s[%d]:  Tag_RISCV_arch has no readable version in '%s': %s\n",
                          FILE__, __LINE__, arch_string.substr(beg, end - beg).c_str(),
                          arch_string.c_str());
        }
        beg = end + 1;
    }
    return true;
}

}
}
