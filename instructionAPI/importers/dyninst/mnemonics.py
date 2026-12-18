# See the dyninst/COPYRIGHT file for copyright information.
#
# We provide the Paradyn Tools (below described as "Paradyn")
# on an AS IS basis, and do not warrant its validity or performance.
# We reserve the right to update, modify, or discontinue this
# software at any time.  We shall have no obligation to supply such
# updates or modifications or any other form of support to you.
#
# By your use of Paradyn, you understand and agree that we (or any
# other person or entity with proprietary rights in Paradyn) are
# under no obligation to provide either maintenance services,
# update services, notices of latent defects, or correction of
# defects for Paradyn.
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this library; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA

"""
Helper functions for reading Dyninst mnemonics.
"""

from Instruction.mnemonics import Mnemonic


def load(src_dir: str, arch: str, prefix: str) -> list[Mnemonic]:
    """
    Parse Dyninst mnemonics in `src_dir` for `arch`

    Parameters:
        src_dir (str): Directory containing Dyninst source tree
        arch (str): The architecture name
        prefix (str): The mnemonic prefix (e.g., `riscv64_op`)

    Returns:
        A list of mnemonics
    """

    arch = arch.lower()

    # Format is '<prefix>_name[ = alias],[comment]'
    mnemonics: list[Mnemonic] = []

    src_file = f"{src_dir}/common/h/mnemonics/{arch}_entryIDs.h"

    def _parse(entry: str):
        if "=" in entry:
            alias, real = [
                s.replace(f"{prefix}_", "", 1).strip() for s in entry.split("=", 1)
            ]
            return real, alias

        name = entry.replace(f"{prefix}_", "", 1)
        return name, ""

    with open(src_file, "r", encoding="utf-8") as f:
        for line in f:
            entry, comment = [s.strip() for s in line.split(",", 1)]
            real, alias = _parse(entry)

            if real == "invalid":
                continue

            mnemonics.append(Mnemonic(real, alias, comment))

    return sorted(mnemonics)
