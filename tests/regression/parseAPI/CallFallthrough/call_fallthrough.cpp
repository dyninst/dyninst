/*
 * Parse a function and report its blocks and exit blocks. On ppc64, a call
 * into another section has a fall-through edge back into the caller's own
 * section; that edge is intraprocedural and the function's blocks after the
 * call, including its returns, belong to it.
 */
#include "CodeObject.h"
#include "CodeSource.h"
#include "Symtab.h"

#include <cstdio>
#include <cstdlib>
#include <iterator>

using namespace Dyninst;
using namespace Dyninst::ParseAPI;

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "Usage: %s <binary> <function>\n", argv[0]);
    return EXIT_FAILURE;
  }

  SymtabAPI::Symtab *symtab{nullptr};
  if (!SymtabAPI::Symtab::openFile(symtab, argv[1])) {
    fprintf(stderr, "Unable to open '%s'\n", argv[1]);
    return EXIT_FAILURE;
  }

  SymtabCodeSource source{symtab};
  CodeObject co{&source};

  char const *name{argv[2]};
  for (Function *f : co.funcs()) {
    if (f->name() != name) {
      continue;
    }
    auto const blocks{std::distance(f->blocks().begin(), f->blocks().end())};
    auto const exits{
        std::distance(f->exitBlocks().begin(), f->exitBlocks().end())};
    printf("%s: %td blocks, %td exit blocks\n", name, blocks, exits);
    return exits > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
  }

  fprintf(stderr, "No function '%s'\n", name);
  return EXIT_FAILURE;
}
