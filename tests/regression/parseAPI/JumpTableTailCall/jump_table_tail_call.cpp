#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"

#include <cstdio>
#include <cstdlib>

/*
 * fixture.S has a jump table in table_tail with one slot at .Lcase0, inside table_tail,
 * and one at the entry of callee. Each slot is its own edge, and only the one into callee
 * is a tail call: callee's blocks are not part of table_tail, and .Lcase0's are.
 */

namespace pa = Dyninst::ParseAPI;

int main(int argc, char **argv) {
  if(argc != 2) {
    std::fprintf(stderr, "Usage: %s <fixture>\n", argv[0]);
    return EXIT_FAILURE;
  }

  auto *sts = new pa::SymtabCodeSource(argv[1]);
  auto *co = new pa::CodeObject(sts);

  pa::Function *table_tail{nullptr};
  pa::Function *callee{nullptr};
  for(auto *f : co->funcs()) {
    if(f->name() == "table_tail") {
      table_tail = f;
    } else if(f->name() == "callee") {
      callee = f;
    }
  }
  if(!table_tail || !callee) {
    std::fprintf(stderr, "FAILED: table_tail or callee not found\n");
    return EXIT_FAILURE;
  }

  // The indirect jump: the block with more than one indirect branch edge.
  int slots{0};
  bool ok{true};
  for(auto *b : table_tail->blocks()) {
    for(auto *e : b->targets()) {
      if(!e->isBranch() || !e->isIndirect() || e->sinkEdge()) {
        continue;
      }
      ++slots;
      bool const into_callee = (e->trg()->start() == callee->addr());
      if(e->isTailCall() != into_callee) {
        std::fprintf(stderr, "FAILED: slot to 0x%lx: isTailCall() is %d, expected %d\n",
                     static_cast<unsigned long>(e->trg()->start()), e->isTailCall(), into_callee);
        ok = false;
      }
    }
  }
  if(slots != 2) {
    std::fprintf(stderr, "FAILED: expected 2 jump-table slots, found %d\n", slots);
    return EXIT_FAILURE;
  }

  if(table_tail->contains(callee->entry())) {
    std::fprintf(stderr, "FAILED: callee's entry block is part of table_tail\n");
    ok = false;
  }

  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
