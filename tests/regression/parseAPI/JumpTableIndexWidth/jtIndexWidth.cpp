#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include "CFG.h"
#include "CodeObject.h"

namespace pa = Dyninst::ParseAPI;

/*
 * Binaries from test_binaries/parseAPI/JumpTableCases/x86_64 whose jump-table index is
 * calculated in a register narrower than 64 bits, and wraps at that width (#2766). Each
 * argument after the file is <function>=<n>: the indirect jump in <function> has exactly n
 * distinct targets. The tables have more entries than their jumps use, so a read past the
 * index range shows as more targets, and one that starts at the wrong slot as other ones.
 */
namespace {

struct jump_case {
  std::string function;
  std::size_t targets;
};

bool run(pa::CodeObject &co, std::vector<jump_case> const &cases) {
  bool ok{true};
  for (auto const &c : cases) {
    pa::Function *func{nullptr};
    for (pa::Function *f : co.funcs()) {
      if (f->name() == c.function) {
        func = f;
      }
    }
    if (func == nullptr) {
      std::cerr << "function " << c.function << " not found\n";
      ok = false;
      continue;
    }
    std::set<Dyninst::Address> targets{};
    for (pa::Block *b : func->blocks()) {
      for (pa::Edge *e : b->targets()) {
        if (e->type() == pa::INDIRECT && !e->sinkEdge()) {
          targets.insert(e->trg_addr());
        }
      }
    }
    if (targets.size() != c.targets) {
      std::cerr << c.function << ": the jump has " << targets.size() << " targets, expected "
                << c.targets << "\n";
      ok = false;
    }
  }
  return ok;
}

}

int main(int argc, char **argv) {
  if (argc < 3) {
    std::cerr << "Usage: " << argv[0] << " <file> <function>=<n>...\n";
    return EXIT_FAILURE;
  }
  std::vector<jump_case> cases{};
  for (char const *arg : std::vector<char const *>(argv + 2, argv + argc)) {
    std::string const spec{arg};
    auto const eq{spec.find('=')};
    if (eq == std::string::npos || eq == 0) {
      std::cerr << "bad argument " << spec << "\n";
      return EXIT_FAILURE;
    }
    cases.push_back({spec.substr(0, eq), std::stoul(spec.substr(eq + 1))});
  }

  pa::SymtabCodeSource scs{argv[1]};
  pa::CodeObject co{&scs};
  return run(co, cases) ? EXIT_SUCCESS : EXIT_FAILURE;
}
