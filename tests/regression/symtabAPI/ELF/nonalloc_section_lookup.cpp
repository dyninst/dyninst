// Rewrites a library whose .strtab is exactly as large as its .dynsym
// (test_binaries/symtabAPI/nonalloc_section_lookup/<arch>/libstrtab.so) and
// checks that the symbol names survive.
//
// The rewriter writes the regenerated dynamic sections from Regions at
// address 0. .strtab is not allocated, so it is at address 0 too: if the
// rewriter looked it up by (address, size), it would find the new .dynsym
// Region, copy the old .strtab, and pair it with the regenerated .symtab.
//
//   nonalloc_section_lookup <library> <output>
//
// The library is read and rewritten, never run, so any host can check it.

#include "Region.h"
#include "Symbol.h"
#include "Symtab.h"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace st = Dyninst::SymtabAPI;

namespace {

unsigned long region_size(st::Symtab *symtab, std::string const &name)
{
  st::Region *r{};
  if (!symtab->findRegion(r, name)) {
    return 0;
  }
  return r->getDiskSize();
}

// The names of the functions in .symtab.
std::set<std::string> symtab_functions(st::Symtab *symtab)
{
  std::vector<st::Symbol *> symbols;
  symtab->getAllSymbols(symbols);
  std::set<std::string> functions;
  for (auto const *s : symbols) {
    if (s->isInSymtab() && s->getType() == st::Symbol::ST_FUNCTION) {
      functions.insert(s->getMangledName());
    }
  }
  return functions;
}

}

int main(int argc, char **argv)
{
  if (argc != 3) {
    std::cerr << "Usage: " << argv[0] << " <library> <output>\n";
    return EXIT_FAILURE;
  }

  st::Symtab *in{};
  if (!st::Symtab::openFile(in, argv[1])) {
    std::cerr << "Unable to open '" << argv[1] << "'\n";
    return EXIT_FAILURE;
  }
  auto const in_functions{symtab_functions(in)};
  if (in_functions.empty()) {
    std::cerr << argv[1] << ": no functions in .symtab\n";
    return EXIT_FAILURE;
  }
  unsigned long const in_strtab{region_size(in, ".strtab")};

  if (!in->emit(argv[2])) {
    std::cerr << "Unable to write '" << argv[2] << "'\n";
    return EXIT_FAILURE;
  }
  st::Symtab *out{};
  if (!st::Symtab::openFile(out, argv[2])) {
    std::cerr << "Unable to open the rewritten '" << argv[2] << "'\n";
    return EXIT_FAILURE;
  }

  int failures{0};

  // The library tests nothing unless the new .dynsym has the old .strtab's size.
  unsigned long const out_dynsym{region_size(out, ".dynsym")};
  if (out_dynsym != in_strtab) {
    std::cerr << argv[2] << ": .dynsym is " << out_dynsym
              << " bytes, the original .strtab " << in_strtab
              << "; the library no longer tests the lookup\n";
    failures++;
  }

  auto const out_functions{symtab_functions(out)};
  for (auto const &name : in_functions) {
    if (out_functions.count(name) == 0) {
      std::cerr << argv[2] << ": " << name << " is not in .symtab\n";
      failures++;
    }
  }

  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
