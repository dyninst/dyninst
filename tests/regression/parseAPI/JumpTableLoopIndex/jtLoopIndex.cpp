#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

#include "CFG.h"
#include "CodeObject.h"

namespace pa = Dyninst::ParseAPI;

/*
 * Binaries from test_binaries/parseAPI/JumpTableCases/x86_64 whose jump table index is a loop
 * counter or is checked by a "!=" test (#2706).  Each argument after the file is
 *   <function>=<n>   the indirect jump in <function> has exactly n distinct targets, or
 *   <function>>=<n>  it has at least n.
 */
int main(int argc, char **argv) {
  if (argc < 3) {
    std::cerr << "Usage: " << argv[0] << " <file> <function>=<n>|<function>>=<n>...\n";
    return EXIT_FAILURE;
  }
  pa::SymtabCodeSource scs{argv[1]};
  pa::CodeObject co{&scs};
  co.parse();

  int bad{0};
  for (int i = 2; i < argc; ++i) {
    std::string spec{argv[i]};
    auto eq = spec.find('=');
    if (eq == std::string::npos || eq == 0) {
      std::cerr << "bad argument " << spec << "\n";
      return EXIT_FAILURE;
    }
    bool atLeast = spec[eq - 1] == '>';
    std::string name = spec.substr(0, atLeast ? eq - 1 : eq);
    unsigned long want = std::stoul(spec.substr(eq + 1));

    pa::Function *func{nullptr};
    for (pa::Function *f : co.funcs())
      if (f->name() == name)
        func = f;
    if (func == nullptr) {
      std::cerr << "function " << name << " not found\n";
      ++bad;
      continue;
    }
    std::set<Dyninst::Address> targets;
    for (pa::Block *b : func->blocks())
      for (pa::Edge *e : b->targets())
        if (e->type() == pa::INDIRECT && !e->sinkEdge())
          targets.insert(e->trg_addr());
    bool ok = atLeast ? targets.size() >= want : targets.size() == want;
    if (!ok) {
      std::cerr << name << ": the jump has " << targets.size() << " targets, expected " << (atLeast ? "at least " : "")
                << want << "\n";
      ++bad;
    }
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
