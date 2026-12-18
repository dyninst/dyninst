// A dynamic relocation's symbol must be the dynamic symbol the relocation names by index, not
// another dynamic symbol with the same name.  The library (test_binaries, symtabAPI/dynsym_version/
// <arch>/libsymver_addr.so) defines foo@V1 and foo@@V2, both dynamic symbols named "foo", and
// takes foo's address, which needs a relocation in .rela.dyn that names foo@@V2.  The expected
// symbol is read from the file: the address of the dynamic symbol at the relocation's index,
// keyed by the slot the relocation writes.  Symtab keeps these relocations in a private table
// (ObjectELF::getDynRelocs) that the rewriter rebuilds .rela.dyn from.
#include "Symbol.h"
#include "Symtab.h"
#include "relocationEntry.h"
#include "symtabAPI/src/Object-elf.h"

#include <elf.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <vector>

namespace st = Dyninst::SymtabAPI;

namespace {

  // Slot -> address of the symbol the relocation names, for every .rela.dyn relocation that
  // names a dynamic symbol called "foo".
  using Expected = std::map<Dyninst::Offset, Dyninst::Offset>;

  bool read_expected(char const *path, Expected &expected) {
    std::ifstream file{path, std::ios::binary};
    std::vector<char> const bytes{std::istreambuf_iterator<char>{file},
                                  std::istreambuf_iterator<char>{}};
    if (bytes.size() < sizeof(Elf64_Ehdr) || bytes[EI_CLASS] != ELFCLASS64) {
      return false;
    }
    auto const *const ehdr{reinterpret_cast<Elf64_Ehdr const *>(bytes.data())};
    auto const *const shdrs{reinterpret_cast<Elf64_Shdr const *>(bytes.data() + ehdr->e_shoff)};
    char const *const shstrs{bytes.data() + shdrs[ehdr->e_shstrndx].sh_offset};
    for (unsigned i{0}; i < ehdr->e_shnum; ++i) {
      if (shdrs[i].sh_type != SHT_RELA || std::strcmp(shstrs + shdrs[i].sh_name, ".rela.dyn") != 0) {
        continue;
      }
      Elf64_Shdr const &symtab{shdrs[shdrs[i].sh_link]};
      char const *const strs{bytes.data() + shdrs[symtab.sh_link].sh_offset};
      auto const *const syms{reinterpret_cast<Elf64_Sym const *>(bytes.data() + symtab.sh_offset)};
      auto const *const relas{reinterpret_cast<Elf64_Rela const *>(bytes.data() + shdrs[i].sh_offset)};
      for (std::size_t j{0}; j < shdrs[i].sh_size / sizeof(Elf64_Rela); ++j) {
        Elf64_Sym const &sym{syms[ELF64_R_SYM(relas[j].r_info)]};
        if (ELF64_R_SYM(relas[j].r_info) != 0 && std::strcmp(strs + sym.st_name, "foo") == 0) {
          expected[relas[j].r_offset] = sym.st_value;
        }
      }
    }
    return true;
  }

}

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "Usage " << argv[0] << ": file\n";
    return EXIT_FAILURE;
  }
  Expected expected{};
  if (!read_expected(argv[1], expected) || expected.empty()) {
    std::cerr << "fixture " << argv[1] << " has no .rela.dyn relocation for foo\n";
    return EXIT_FAILURE;
  }
  st::Symtab *obj{nullptr};
  if (!st::Symtab::openFile(obj, argv[1])) {
    std::cerr << "cannot open " << argv[1] << '\n';
    return EXIT_FAILURE;
  }
  auto *const elf{dynamic_cast<st::ObjectELF *>(obj->getObject())};
  if (elf == nullptr) {
    std::cerr << "not an ELF object\n";
    return EXIT_FAILURE;
  }

  int bad{0};
  unsigned seen{0};
  for (st::relocationEntry const &r : elf->getDynRelocs()) {
    auto const want{expected.find(r.rel_addr())};
    if (want == expected.end()) {
      continue;
    }
    ++seen;
    st::Symbol const *const sym{r.getDynSym()};
    if (sym == nullptr) {
      std::cerr << std::hex << ".rela.dyn relocation of slot 0x" << r.rel_addr()
                << " has no symbol, expected the one at 0x" << want->second << '\n';
      ++bad;
    } else if (sym->getOffset() != want->second) {
      std::cerr << std::hex << ".rela.dyn relocation of slot 0x" << r.rel_addr()
                << " has the symbol at 0x" << sym->getOffset() << ", expected the one at 0x"
                << want->second << '\n';
      ++bad;
    }
  }
  if (seen != expected.size()) {
    std::cerr << "the .rela.dyn table has " << seen << " of the " << expected.size()
              << " relocations for foo\n";
    ++bad;
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
