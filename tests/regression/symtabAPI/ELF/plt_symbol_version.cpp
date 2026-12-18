// A PLT relocation's symbol must be the dynamic symbol the relocation names by index, not another
// dynamic symbol with the same name.  The library (test_binaries, symtabAPI/dynsym_version/<arch>/
// libsymver.so) defines foo@V1 (foo_v1) and foo@@V2 (foo_v2), both dynamic symbols named "foo",
// and calls each through its own PLT stub.
//
// The expected symbol of each relocation is read from the file itself: the address of the
// dynamic symbol at the relocation's index, keyed by the GOT slot the relocation writes.  Every
// binding-table entry for one of those slots must carry that symbol.
//
// On ppc64 the binding table also has an entry for each stub the linker names in .symtab
// (00000018.plt_call.foo@V1 and 00000018.plt_call.foo@@V2), at the stub's address.  Such an entry
// must carry the version in the stub's name, and that version's GOT slot.
#include "Symbol.h"
#include "Symtab.h"
#include "relocationEntry.h"

#include <elf.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace st = Dyninst::SymtabAPI;

namespace {

  // GOT slot -> address of the symbol the relocation names, for every .rela.plt relocation that
  // names a dynamic symbol called "foo".
  using Expected = std::map<Dyninst::Offset, Dyninst::Offset>;

  // Address of a named linker stub for foo -> address of the version its name says.
  using Stubs = std::map<Dyninst::Offset, Dyninst::Offset>;

  // The stubs named <hex>.plt_call.foo@V1 and <hex>.plt_call.foo@@V2 in .symtab, with foo_v1's
  // and foo_v2's addresses.
  void read_stubs(std::vector<char> const &bytes, Elf64_Shdr const *shdrs,
                  Elf64_Shdr const &symtab, Stubs &stubs) {
    char const *const strs{bytes.data() + shdrs[symtab.sh_link].sh_offset};
    auto const *const syms{reinterpret_cast<Elf64_Sym const *>(bytes.data() + symtab.sh_offset)};
    std::size_t const count{symtab.sh_size / sizeof(Elf64_Sym)};
    std::map<std::string, Dyninst::Offset> version_address{};
    for (std::size_t j{0}; j < count; ++j) {
      std::string const name{strs + syms[j].st_name};
      if (name == "foo_v1") {
        version_address["V1"] = syms[j].st_value;
      } else if (name == "foo_v2") {
        version_address["V2"] = syms[j].st_value;
      }
    }
    std::string const marker{".plt_call.foo@"};
    for (std::size_t j{0}; j < count; ++j) {
      std::string const name{strs + syms[j].st_name};
      std::string::size_type const at{name.find(marker)};
      if (at == std::string::npos) {
        continue;
      }
      std::string::size_type const version_start{name.find_first_not_of('@', at + marker.size())};
      if (version_start == std::string::npos) {
        continue;
      }
      auto const def{version_address.find(name.substr(version_start))};
      if (def != version_address.end()) {
        stubs[syms[j].st_value] = def->second;
      }
    }
  }

  bool read_expected(char const *path, Expected &expected, Stubs &stubs) {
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
      if (shdrs[i].sh_type == SHT_SYMTAB) {
        read_stubs(bytes, shdrs, shdrs[i], stubs);
      }
      if (shdrs[i].sh_type != SHT_RELA || std::strcmp(shstrs + shdrs[i].sh_name, ".rela.plt") != 0) {
        continue;
      }
      Elf64_Shdr const &symtab{shdrs[shdrs[i].sh_link]};
      if (symtab.sh_type != SHT_DYNSYM) {
        continue;
      }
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

  // Checks every entry whose slot `expected` knows.  Returns the number of mismatches and adds
  // the slots seen to `seen`.
  int check(std::vector<st::relocationEntry> const &entries, Expected const &expected,
            std::set<Dyninst::Offset> &seen) {
    int bad{0};
    for (st::relocationEntry const &r : entries) {
      auto const want{expected.find(r.rel_addr())};
      if (want == expected.end()) {
        continue;
      }
      seen.insert(r.rel_addr());
      st::Symbol const *const sym{r.getDynSym()};
      if (sym == nullptr) {
        std::cerr << std::hex << "PLT relocation of slot 0x" << r.rel_addr()
                  << " has no symbol, expected the one at 0x" << want->second << '\n';
        ++bad;
      } else if (sym->getOffset() != want->second) {
        std::cerr << std::hex << "PLT relocation of slot 0x" << r.rel_addr()
                  << " has the symbol at 0x" << sym->getOffset() << ", expected the one at 0x"
                  << want->second << '\n';
        ++bad;
      }
    }
    return bad;
  }

  // Checks every entry at a named stub's address.  Returns the number of mismatches and adds the
  // stubs seen to `seen`.
  int check_stubs(std::vector<st::relocationEntry> const &entries, Expected const &expected,
                  Stubs const &stubs, std::set<Dyninst::Offset> &seen) {
    int bad{0};
    for (st::relocationEntry const &r : entries) {
      auto const want{stubs.find(r.target_addr())};
      if (want == stubs.end()) {
        continue;
      }
      seen.insert(r.target_addr());
      st::Symbol const *const sym{r.getDynSym()};
      auto const slot{expected.find(r.rel_addr())};
      if (sym == nullptr || sym->getOffset() != want->second || slot == expected.end() ||
          slot->second != want->second) {
        std::cerr << std::hex << "stub at 0x" << r.target_addr() << " has the symbol at 0x"
                  << (sym == nullptr ? 0 : sym->getOffset()) << " and the slot 0x" << r.rel_addr()
                  << ", expected the symbol at 0x" << want->second << " and its slot\n";
        ++bad;
      }
    }
    return bad;
  }

}

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "Usage " << argv[0] << ": file\n";
    return EXIT_FAILURE;
  }
  Expected expected{};
  Stubs stubs{};
  if (!read_expected(argv[1], expected, stubs) || expected.size() != 2) {
    std::cerr << "fixture " << argv[1] << " lacks two .rela.plt relocations for foo\n";
    return EXIT_FAILURE;
  }
  st::Symtab *obj{nullptr};
  if (!st::Symtab::openFile(obj, argv[1])) {
    std::cerr << "cannot open " << argv[1] << '\n';
    return EXIT_FAILURE;
  }

  std::vector<st::relocationEntry> fbt{};
  obj->getFuncBindingTable(fbt);
  std::set<Dyninst::Offset> seen{};
  int bad{check(fbt, expected, seen)};
  if (seen.size() != expected.size()) {
    std::cerr << "the binding table has " << seen.size() << " of the " << expected.size()
              << " slots for foo\n";
    ++bad;
  }
  std::set<Dyninst::Offset> stubs_seen{};
  bad += check_stubs(fbt, expected, stubs, stubs_seen);
  if (stubs_seen.size() != stubs.size()) {
    std::cerr << "the binding table has " << stubs_seen.size() << " of the " << stubs.size()
              << " named stubs for foo\n";
    ++bad;
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
