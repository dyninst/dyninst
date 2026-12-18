// An IRELATIVE relocation in .rela.plt names no symbol (index 0); Symtab gives its entry the
// resolver function, found by the relocation's addend.  The library (test_binaries,
// symtabAPI/dynsym_version/x86_64/libirelative.so) also has an unnamed dynamic symbol, as older
// linkers' section symbols are, and that symbol must not replace the resolver.
#include "Symbol.h"
#include "Symtab.h"
#include "relocationEntry.h"

#include <elf.h>

#include <cstdlib>
#include <iostream>
#include <vector>

namespace st = Dyninst::SymtabAPI;

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "Usage " << argv[0] << ": file\n";
    return EXIT_FAILURE;
  }
  st::Symtab *obj{nullptr};
  if (!st::Symtab::openFile(obj, argv[1])) {
    std::cerr << "cannot open " << argv[1] << '\n';
    return EXIT_FAILURE;
  }
  std::vector<st::Symbol *> resolvers{};
  if (!obj->findSymbol(resolvers, "impl_resolver", st::Symbol::ST_FUNCTION) || resolvers.empty()) {
    std::cerr << "symbol impl_resolver not found\n";
    return EXIT_FAILURE;
  }
  Dyninst::Offset const resolver{resolvers.front()->getOffset()};

  std::vector<st::relocationEntry> fbt{};
  obj->getFuncBindingTable(fbt);
  int found{0};
  int bad{0};
  for (st::relocationEntry const &r : fbt) {
    if (r.getRelType() != R_X86_64_IRELATIVE) {
      continue;
    }
    ++found;
    st::Symbol const *const sym{r.getDynSym()};
    if (sym == nullptr) {
      std::cerr << "IRELATIVE entry has no symbol, expected the resolver\n";
      ++bad;
    } else if (sym->getOffset() != resolver) {
      std::cerr << std::hex << "IRELATIVE entry has the symbol \"" << sym->getMangledName()
                << "\" at 0x" << sym->getOffset() << ", expected the resolver at 0x" << resolver
                << '\n';
      ++bad;
    }
  }
  if (found != 1) {
    std::cerr << "expected 1 IRELATIVE entry, found " << found << '\n';
    ++bad;
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
