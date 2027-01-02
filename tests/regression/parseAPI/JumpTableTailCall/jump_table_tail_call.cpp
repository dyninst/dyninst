#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"

#include <cstdio>
#include <cstdlib>

/*
 * fixture.S has a jump table in table_tail with one slot at .Lcase0, inside table_tail,
 * and one at the entry of callee. Each slot is its own edge, and only the one into callee
 * is a tail call: callee's blocks are not part of table_tail, and .Lcase0's are.
 *
 * vd's table has a slot at the entry of target_fn that only the value-driven re-read of
 * the table finds. It is judged the same way: a tail call, and target_fn's entry block is
 * not part of vd.
 */

namespace pa = Dyninst::ParseAPI;

namespace {

  pa::Function *find_function(pa::CodeObject *co, char const *name) {
    for(auto *f : co->funcs()) {
      if(f->name() == name) {
        return f;
      }
    }
    return nullptr;
  }

  // Checks every jump-table slot of caller: exactly the slots into callee's entry are tail
  // calls, and callee's entry block is not part of caller. Returns the number of slots, or
  // -1 on a failure.
  int check_slots(pa::Function *caller, pa::Function *callee) {
    int slots{0};
    bool ok{true};
    for(auto *b : caller->blocks()) {
      for(auto *e : b->targets()) {
        if(!e->isBranch() || !e->isIndirect() || e->sinkEdge()) {
          continue;
        }
        ++slots;
        bool const into_callee{e->trg()->start() == callee->addr()};
        if(e->isTailCall() != into_callee) {
          std::fprintf(stderr, "FAILED: %s: slot to 0x%lx: isTailCall() is %d, expected %d\n",
                       caller->name().c_str(), static_cast<unsigned long>(e->trg()->start()),
                       e->isTailCall(), into_callee);
          ok = false;
        }
      }
    }
    if(caller->contains(callee->entry())) {
      std::fprintf(stderr, "FAILED: %s's entry block is part of %s\n", callee->name().c_str(),
                   caller->name().c_str());
      ok = false;
    }
    return ok ? slots : -1;
  }

}

int main(int argc, char **argv) {
  if(argc != 2) {
    std::fprintf(stderr, "Usage: %s <fixture>\n", argv[0]);
    return EXIT_FAILURE;
  }

  auto *sts{new pa::SymtabCodeSource(argv[1])};
  auto *co{new pa::CodeObject(sts)};

  pa::Function *table_tail{find_function(co, "table_tail")};
  pa::Function *callee{find_function(co, "callee")};
  pa::Function *vd{find_function(co, "vd")};
  pa::Function *target_fn{find_function(co, "target_fn")};
  if(!table_tail || !callee || !vd || !target_fn) {
    std::fprintf(stderr, "FAILED: table_tail, callee, vd or target_fn not found\n");
    return EXIT_FAILURE;
  }

  bool ok{true};
  int const table_tail_slots{check_slots(table_tail, callee)};
  if(table_tail_slots < 0) {
    ok = false;
  } else if(table_tail_slots != 2) {
    std::fprintf(stderr, "FAILED: expected 2 jump-table slots in table_tail, found %d\n", table_tail_slots);
    ok = false;
  }

  // vd's slot into target_fn must have been found at all, or the check above proves nothing.
  bool reached{false};
  for(auto *b : vd->blocks()) {
    for(auto *e : b->targets()) {
      if(e->isBranch() && e->isIndirect() && !e->sinkEdge() && e->trg()->start() == target_fn->addr()) {
        reached = true;
      }
    }
  }
  if(!reached) {
    std::fprintf(stderr, "FAILED: vd has no jump-table slot to target_fn\n");
    ok = false;
  }
  if(check_slots(vd, target_fn) < 0) {
    ok = false;
  }

  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
