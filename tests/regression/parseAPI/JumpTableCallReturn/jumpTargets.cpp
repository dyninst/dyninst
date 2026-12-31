/*
 * Parse a binary from test_binaries/parseAPI/JumpTableCases and check each indirect jump of
 * one function: the jump must have exactly the given number of targets, all in the function,
 * and no unresolved edge.  A jump whose index bound is wrong resolves to too few targets (or
 * only the unresolved edge), and one whose bound is lost reads past its table and gains
 * targets.
 */
#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "Symtab.h"

#include <cstdio>
#include <cstdlib>

using namespace Dyninst;
using namespace Dyninst::ParseAPI;

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr, "Usage: %s <binary> <function> <cases>\n", argv[0]);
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
  long const expected{std::strtol(argv[3], nullptr, 10)};
  for (Function *f : co.funcs()) {
    if (f->name() != name) {
      continue;
    }
    int jumps{0};
    bool ok{true};
    for (Block *b : f->blocks()) {
      bool isJump{false};
      long cases{0};
      for (Edge *e : b->targets()) {
        if (!e->isBranch() || !e->isIndirect()) {
          continue;
        }
        isJump = true;
        if (e->sinkEdge()) {
          fprintf(stderr, "jump at 0x%lx has an unresolved edge\n", b->last());
          ok = false;
        } else if (!f->contains(e->trg())) {
          fprintf(stderr, "jump at 0x%lx has the target 0x%lx outside %s\n", b->last(),
                  e->trg_addr(), name);
          ok = false;
        } else {
          ++cases;
        }
      }
      if (!isJump) {
        continue;
      }
      ++jumps;
      printf("jump at 0x%lx: %ld targets\n", b->last(), cases);
      if (cases != expected) {
        fprintf(stderr, "jump at 0x%lx has %ld targets, expected %ld\n", b->last(), cases,
                expected);
        ok = false;
      }
    }
    if (jumps == 0) {
      fprintf(stderr, "No indirect jump in '%s'\n", name);
      return EXIT_FAILURE;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
  }

  fprintf(stderr, "No function '%s'\n", name);
  return EXIT_FAILURE;
}
