/*
 * Parse tail_call_correction.S and check the CFG around the jump that
 * finalization marks a tail call: tail_caller does not contain the callee's
 * blocks, and the callee's returns go only to the fall-throughs of the calls
 * to the callee, not to the fall-through of the call to tail_caller.
 */
#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "Symtab.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

using namespace Dyninst;
using namespace Dyninst::ParseAPI;

namespace {

Function *find_function(CodeObject &co, std::string const &name) {
  for (Function *f : co.funcs()) {
    if (f->name() == name) {
      return f;
    }
  }
  fprintf(stderr, "No function '%s'\n", name.c_str());
  return nullptr;
}

// The block that the only call in f calls
Block *call_target(Function *f) {
  for (Edge *e : f->callEdges()) {
    if (e->type() == CALL) {
      return e->trg();
    }
  }
  fprintf(stderr, "%s has no call\n", f->name().c_str());
  return nullptr;
}

}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: %s <binary>\n", argv[0]);
    return EXIT_FAILURE;
  }

  SymtabAPI::Symtab *symtab{nullptr};
  if (!SymtabAPI::Symtab::openFile(symtab, argv[1])) {
    fprintf(stderr, "Unable to open '%s'\n", argv[1]);
    return EXIT_FAILURE;
  }

  SymtabCodeSource source{symtab};
  CodeObject co{&source};
  co.parse();

  Function *caller{find_function(co, "caller")};
  Function *tail_caller{find_function(co, "tail_caller")};
  Function *direct_caller{find_function(co, "direct_caller")};
  if (!caller || !tail_caller || !direct_caller) {
    return EXIT_FAILURE;
  }
  Block *callee_entry{call_target(direct_caller)};
  if (!callee_entry) {
    return EXIT_FAILURE;
  }
  Function *callee{co.findFuncByEntry(callee_entry->region(), callee_entry->start())};
  if (!callee) {
    fprintf(stderr, "No function at %lx\n", callee_entry->start());
    return EXIT_FAILURE;
  }

  int bad{0};

  // The jump from tail_caller to the callee is a tail call.
  bool tail_call{false};
  for (Edge *e : tail_caller->callEdges()) {
    if (e->trg() == callee_entry && e->isTailCall()) {
      tail_call = true;
    }
  }
  if (!tail_call) {
    fprintf(stderr, "tail_caller has no tail call to %lx\n", callee_entry->start());
    ++bad;
  }

  for (Block *b : callee->blocks()) {
    if (tail_caller->contains(b)) {
      fprintf(stderr, "tail_caller contains the callee's block [%lx,%lx)\n", b->start(), b->end());
      ++bad;
    }
  }

  // Fall-through addresses of the calls into the callee
  std::set<Address> call_fallthroughs;
  for (Edge *e : callee_entry->sources()) {
    if (e->type() == CALL) {
      call_fallthroughs.insert(e->src()->end());
    }
  }

  // Every return edge of the callee goes to one of them, and each has one.
  std::set<Address> returned_to;
  for (Block *b : callee->returnBlocks()) {
    for (Edge *e : b->targets()) {
      if (e->type() != RET || e->sinkEdge()) {
        continue;
      }
      Address const trg{e->trg()->start()};
      printf("return edge %lx -> %lx\n", b->last(), trg);
      returned_to.insert(trg);
      if (call_fallthroughs.count(trg) == 0) {
        fprintf(stderr, "return edge %lx -> %lx does not go to the fall-through of a call to %lx\n",
                b->last(), trg, callee_entry->start());
        ++bad;
      }
    }
  }
  for (Address ft : call_fallthroughs) {
    if (returned_to.count(ft) == 0) {
      fprintf(stderr, "no return edge from %lx to the call fall-through %lx\n", callee_entry->start(), ft);
      ++bad;
    }
  }

  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
