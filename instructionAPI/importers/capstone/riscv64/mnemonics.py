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
Mnemonics for RISCV-64
"""

from capstone import mnemonics as capm
from dyninst import mnemonics as dynm
from Instruction.mnemonics import Mnemonic, MnemonicParser


class MnemonicParserRISCV64(MnemonicParser):
    """The mnemonic parser for RISCV-64"""

    def __init__(self, cap_dir: str, dyn_dir: str):
        super(MnemonicParserRISCV64, self).__init__()
        self.external_ = _load_cap(cap_dir)
        self.dyninst_ = _load_dyn(dyn_dir, self.dyninst_prefix)
        self.aliases_ = capm.load_aliases(cap_dir, "riscv")
        self.pseudo_ = [Mnemonic("INVALID")]

        _clean(self.external_, self.aliases_)

    @property
    def dyninst_prefix(self) -> str:
        return "riscv64_op"


def _load_dyn(dyn_dir: str, prefix: str) -> list[Mnemonic]:
    """Load the mnemonics from Dyninst and apply fixes"""
    dyninst = dynm.load(dyn_dir, "riscv64", prefix)
    del dyninst[dyninst.index("INVALID")]
    return dyninst


def _load_cap(cap_dir: str) -> list[Mnemonic]:
    """Load the mnemonics from Capstone and apply fixes"""
    capstone = capm.load(cap_dir, "riscv")

    for m in capstone:
        if "aqrl" in m.name:
            m.name = m.name.replace("aqrl", "aq_rl")

    return capstone


def _clean(capstone: list[Mnemonic], aliases: list[Mnemonic]) -> list[Mnemonic]:
    """Fix inconsistencies in the Capstone mnemonics"""
    capm.dedupe(capstone, aliases)

    # C_ADD_HINT is included as an alias, but not as a real instruction
    def _remove(x: list[Mnemonic]):
        todelete: list[int] = []
        for i, m in enumerate(x):
            if m.name == "c_add_hint" or m.alias == "c_add_hint":
                todelete.append(i)

        # They must be deleted in reverse order so the indices are still valid
        # after each deletion
        todelete.reverse()
        for d in todelete:
            del x[d]

    _remove(capstone)
    _remove(aliases)


def load(cap_dir: str, dyn_dir: str) -> MnemonicParserRISCV64:
    return MnemonicParserRISCV64(cap_dir, dyn_dir)
