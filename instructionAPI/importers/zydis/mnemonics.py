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
Mnemonics for 32- and 64-bit x86 from Zydis
"""

from dyninst import mnemonics as dynm
from Instruction.mnemonics import Mnemonic, MnemonicParser

import re


class MnemonicParserX86(MnemonicParser):
    """The mnemonic parser for 32- and 64-bit x86"""

    def __init__(self, zydis_dir: str, dyn_dir: str):
        super(MnemonicParserX86, self).__init__()
        self.external_ = _load_zydis(zydis_dir)
        self.dyninst_ = dynm.load(dyn_dir, "x86", self.dyninst_prefix)
        self.pseudo_ = _load_pseudo()
        self.aliases_ = _load_aliases()

        # Zydis only has 'ret', but Dyninst distinguishes between near
        # and far returns.
        self.missing_ = [Mnemonic("retf", "ret_far")]

        # Zydis doesn't distinguish between near and far returns,
        # but Dyninst does. The decoder will need to account for this.
        self.external_[self.external_.index("ret")].alias = "ret_near"

    @property
    def dyninst_prefix(self) -> str:
        return "e"


def _load_pseudo() -> [Mnemonic]:
    """Pseudo mnemonics used by Dyninst"""
    return [
        Mnemonic("No_Entry", "INVALID"),
        # These should be replaced with the actual mnemonics they represent
        Mnemonic("fp_generic"),
        Mnemonic("int80"),
        Mnemonic("jb_jnaej_j"),
        Mnemonic("jcxz_jec"),
        Mnemonic("jnb_jae_j"),
        Mnemonic("movlps_movhlps"),
        Mnemonic("movhps_movlhps"),
        Mnemonic("movsd_sse"),
        Mnemonic("pextrd_pextrq"),
        Mnemonic("pinsrd_pinsrq"),
        Mnemonic("prefetch_w"),
        Mnemonic("lcall"),
        Mnemonic("undecoded"),
    ]


def _load_aliases() -> [Mnemonic]:
    # x86 has a great many aliased opcodes. This table represents the mappings between
    # the various mnemonics associated with those opcodes. There are also opcodes with
    # distinct values that map to the same mnemonic (e.g., 0x14 and 0x15 are "ADC").
    # Those are left to Zydis to figure out. We just represent the single mnemonic
    # as defined in the SDM.
    #
    #   AT&T aliases (e.g., call vs callq) are not included.
    #
    #   Aliases that come from the LLVM tablegen files are marked as such. Otherwise,
    #   they come from the Volume 2 Instruction Set Referece in the Intel 64 and IA-32
    #   Architectures Software Developer’s Manual (SDM) June 2021 edition with a heading like
    #   X/Y (e.g., CBW/CWDE/CDQE).
    #
    #  All conditional operations are included.
    #    Aliases for the FCMOVcc or LOOPcc mnemonics do not exist.
    return [
        Mnemonic("cqo", "cdq"),
        Mnemonic("cqo", "cwd"),
        Mnemonic("cmovb", "cmovc"),
        Mnemonic("cmovb", "cmovnae"),
        Mnemonic("cmovae", "cmovnb"),
        Mnemonic("cmovae", "cmovnc"),
        Mnemonic("cmove", "cmovz"),
        Mnemonic("cmovne", "cmovnz"),
        Mnemonic("cmovbe", "cmovna"),
        Mnemonic("cmova", "cmovnbe"),
        Mnemonic("cmovp", "cmovpe"),
        Mnemonic("cmovnp", "cmovpo"),
        Mnemonic("cmovl", "cmovnge"),
        Mnemonic("cmovge", "cmovnl"),
        Mnemonic("cmovle", "cmovng"),
        Mnemonic("cmovg", "cmovnle"),
        Mnemonic("fcompi", "fcomip"),
        Mnemonic("fucomip", "fucompi"),
        Mnemonic("jb", "jc"),
        Mnemonic("jb", "jnae"),
        Mnemonic("jae", "jnb"),
        Mnemonic("jae", "jnc"),
        Mnemonic("je", "jz"),
        Mnemonic("jne", "jnz"),
        Mnemonic("jbe", "jna"),
        Mnemonic("ja", "jnbe"),
        Mnemonic("jp", "jpe"),
        Mnemonic("jnp", "jpo"),
        Mnemonic("jl", "jnge"),
        Mnemonic("jge", "jnl"),
        Mnemonic("jle", "jng"),
        Mnemonic("jg", "jnle"),
        Mnemonic("lods", "lodsb"),
        Mnemonic("loope", "loopz"),
        Mnemonic("loopne", "loopnz"),
        Mnemonic("setb", "setc"),
        Mnemonic("setb", "setnae"),
        Mnemonic("setae", "setnb"),
        Mnemonic("setae", "setnc"),
        Mnemonic("sete", "setz"),
        Mnemonic("setne", "setnz"),
        Mnemonic("setbe", "setna"),
        Mnemonic("seta", "setnbe"),
        Mnemonic("setp", "setpe"),
        Mnemonic("setnp", "setpo"),
        Mnemonic("setl", "setnge"),
        Mnemonic("setge", "setnl"),
        Mnemonic("setle", "setng"),
        Mnemonic("setg", "setnle"),
        Mnemonic("wait", "fwait"),
        Mnemonic("xlat", "xlatb"),
    ]


def _load_zydis(zydis_dir: str) -> [Mnemonic]:
    _ignored = [
        # 8.3.13 Unsupported x87 FPU Instructions
        Mnemonic("fsetpm287_nop"),
        # Dyninst uses 'e_No_Entry'
        Mnemonic("invalid"),
    ]

    # Format is 'ZYDIS_MNEMONIC_NAME'
    reg = re.compile(r"ZYDIS_MNEMONIC_(\w+),")
    mnemonics: [Mnemonic] = []

    file = f"{zydis_dir}/include/Zydis/Generated/EnumMnemonic.h"
    with open(file, "r", encoding="utf-8") as f:
        for line in f:
            if "ZYDIS_MNEMONIC_MAX_VALUE" in line:
              break

            line = re.sub(r"\s", "", line)
            matches = reg.search(line)
            if not matches:
                continue

            if len(matches.groups()) != 1:
                raise RuntimeError(f"Found too many matches in '{line}'")

            mnemonics.append(Mnemonic(matches.group(1).lower()))

    for i in _ignored:
        mnemonics.remove(i)

    return sorted(mnemonics)


def load(zydis_dir: str, dyn_dir: str) -> MnemonicParserX86:
    return MnemonicParserX86(zydis_dir, dyn_dir)
