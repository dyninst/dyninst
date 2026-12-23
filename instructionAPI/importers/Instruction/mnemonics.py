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
An architecture-agnostic representation of an instruction mnemonic.
"""

from dataclasses import dataclass


@dataclass
class Mnemonic:
    """
    An instruction mnemonic with name `name` and optional
    alias name `alias` and a comment `comment`.
    """

    name: str
    alias: str = ""
    comment: str = ""

    def __lt__(self, other):
        return self.name < other.name or (
            self.name == other.name and self.alias < other.alias
        )

    def __hash__(self):
        return hash((self.name, self.alias))

    def __format__(self, fmt: str) -> str:
        return f"({self.name}, alias='{self.alias}')"

    def __eq__(self, rhs):
        if isinstance(rhs, str):
            return self.name == rhs

        return self.name == rhs.name and self.alias == rhs.alias


class MnemonicParser(object):
    def __init__(self):
        self.external_: list[Mnemonic] = []
        self.dyninst_: list[Mnemonic] = []
        self.aliases_: list[Mnemonic] = []
        self.pseudo_: list[Mnemonic] = []
        self.missing_: list[Mnemonic] = []

    @property
    def dyninst_prefix(self) -> str: ...

    @property
    def aliases(self) -> list[Mnemonic]:
        return self.aliases_

    @property
    def dyninst(self) -> list[Mnemonic]:
        return self.dyninst_

    @property
    def external(self) -> list[Mnemonic]:
        return self.external_

    @property
    def pseudo(self) -> list[Mnemonic]:
        return self.pseudo_

    @property
    def missing(self) -> list[Mnemonic]:
        return self.missing_
