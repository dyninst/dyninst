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
Helper functions for reading Capstone mnemonics.
"""

import re

from Instruction.mnemonics import Mnemonic


def load(src_dir: str, arch: str) -> list[Mnemonic]:
    """
    Parse normal mnemonics from Capstone installation in `src_dir` for `arch`

    Parameters:
        src_dir (str): Directory containing Capstone arch file
        arch (str): The architecture prefix (`arch`_INS)

    Returns:
        A list of mnemonics
    """

    arch = arch.upper()

    src_file = f"{src_dir}/include/capstone/{arch.lower()}.h"
    with open(src_file, "r", encoding="utf-8") as fd:
        mnemonics: list[str] = []

        prefix = f"{arch}_INS"
        for line in fd:
            if not prefix in line:
                continue

            if f"{prefix}_ENDING" in line:
                break

            # Remove all whitespace
            line = re.sub(r"\s", "", line)

            # Format: '<arch>_INS_<MNEMONIC>,'
            mnemonic = line.replace(f"{prefix}_", "").replace(",", "").lower()

            # Skip the invalid marker, Dyninst has its own
            if mnemonic == "invalid":
                continue

            mnemonics.append(Mnemonic(mnemonic))

    return sorted(mnemonics)


def load_aliases(src_dir: str, arch: str) -> list[Mnemonic]:
    """
    Parse alias mnemonics from Capstone installation in `src_dir` for `arch`

    Parameters:
        src_dir (str): Directory containing Capstone arch file
        arch (str): The architecture prefix (`arch`_INS_ALIAS)

    Returns:
        A dictionary of mnemonics/alias pairs
    """

    arch = arch.upper()

    src_file = f"{src_dir}/include/capstone/{arch.lower()}.h"
    with open(src_file, "r", encoding="utf-8") as fd:
        mnemonics: list[Mnemonic] = []

        prefix = f"{arch}_INS_ALIAS"

        # Aliase subsection starts with `<arch>_INS_ALIAS_BEGIN`
        for line in fd:
            if f"{prefix}_BEGIN" in line:
                break

        # Format: '<arch>_INS_ALIAS_<MNEMONIC>, // Real instr.: <arch>_<ALIAS>'
        pattern_alias = re.compile(rf"\s*{arch}_INS_ALIAS_(\w+)")
        pattern_real = re.compile(rf",\s*// Real instr\.\: {arch}_(.+)$")

        def _domatch(pattern, text, required):
            match = pattern.search(text)

            if not match:
                if not required:
                    return None

                raise RuntimeError(f"Failed to find match for '{text}'")

            if len(match.groups()) != 1:
                raise RuntimeError(f"Found too many matches: '{pattern}' -> '{text}'")

            return match[1].lower()

        for line in fd:
            if not prefix in line:
                continue

            # Alias subsection ends with `<arch>_INS_ALIAS_END`
            if f"{prefix}_END" in line:
                break

            alias = _domatch(pattern_alias, line, required=True)
            real = _domatch(pattern_real, line, required=False)

            # Some architectures have aliases without a reference to the real register
            if not real:
                real = ""

            # Ignore aliases that have the same name as the real one
            if alias == real:
                continue

            mnemonics.append(Mnemonic(real, alias))

    return sorted(mnemonics)


def dedupe(capstone: list[Mnemonic], aliases: list[Mnemonic]) -> list[Mnemonic]:
    """
    Remove aliases from `aliases` that are in `capstone`

    Example:
        On riscv64, "li" is listed both as a real instruction and as an alias of "addi"

          RISCV_INS_LI,
          RISCV_INS_ALIAS_LI, // Real instr.: RISCV_ADDI

        A single name cannot be both a real instruction and an alias, so we treat this
        case as a real instruction and delete the alias. It's unclear why these
        ambiguities exist in Capstone.
    """

    def _get_known(name: str) -> Mnemonic | None:
        for m in capstone:
            if m.name == name:
                return m
        return None

    todelete = []
    for i, m in enumerate(aliases):
        if _get_known(m.alias) is not None:
            todelete.append(i)

    # They must be deleted in reverse order so that the indices are still valid
    # after each deletion
    todelete.reverse()

    for d in todelete:
        del aliases[d]
