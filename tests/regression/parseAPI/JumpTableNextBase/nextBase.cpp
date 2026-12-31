#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "CFG.h"
#include "CodeObject.h"

namespace pa = Dyninst::ParseAPI;

/*
 * Each fixture in this directory has jump tables laid out so that reading one of them wrongly
 * costs another one cases (see the comment at the top of each fixture).  Arguments: the fixture,
 * then name=cases for each function to check.  Every jump in a checked function must have exactly
 * that many targets, all in the function, and no unresolved edge.  A function's extent runs from
 * its address to the next function's.
 */
int main(int argc, char **argv) {
  if (argc < 3) {
    std::cerr << "Usage: " << argv[0] << " <file> <function>=<cases>...\n";
    return EXIT_FAILURE;
  }
  pa::SymtabCodeSource scs{argv[1]};
  pa::CodeObject co{&scs};

  std::vector<Dyninst::Address> starts;
  std::map<std::string, Dyninst::Address> byName;
  for (pa::Function *f : co.funcs()) {
    starts.push_back(f->addr());
    byName[f->name()] = f->addr();
  }
  std::sort(starts.begin(), starts.end());
  auto extentOf = [&starts](Dyninst::Address a) {
    auto it{std::upper_bound(starts.begin(), starts.end(), a)};
    Dyninst::Address const lo{*std::prev(it)};
    Dyninst::Address const hi{it == starts.end() ? Dyninst::ADDRESS_INVALID : *it};
    return std::make_pair(lo, hi);
  };

  int bad{0};
  for (int i = 2; i < argc; ++i) {
    char const *eq{std::strchr(argv[i], '=')};
    if (eq == nullptr) {
      std::cerr << "bad argument '" << argv[i] << "'\n";
      return EXIT_FAILURE;
    }
    std::string const name(argv[i], static_cast<std::size_t>(eq - argv[i]));
    int const expected{std::atoi(eq + 1)};
    auto const f{byName.find(name)};
    if (f == byName.end()) {
      std::cerr << "function " << name << " not found\n";
      return EXIT_FAILURE;
    }
    auto const extent{extentOf(f->second)};

    // The jumps whose block lies in the function's extent, each once: blocks can be listed
    // by more than one function.
    std::vector<pa::Block *> jumps;
    for (pa::Function *g : co.funcs()) {
      for (pa::Block *b : g->blocks()) {
        if (b->last() < extent.first || b->last() >= extent.second) {
          continue;
        }
        for (pa::Edge *e : b->targets()) {
          if (e->type() == pa::INDIRECT && std::find(jumps.begin(), jumps.end(), b) == jumps.end()) {
            jumps.push_back(b);
          }
        }
      }
    }
    if (jumps.empty()) {
      std::cerr << "no jump with indirect edges in " << name << '\n';
      ++bad;
    }
    for (pa::Block *b : jumps) {
      int cases{0};
      for (pa::Edge *e : b->targets()) {
        if (e->type() != pa::INDIRECT) {
          continue;
        }
        if (e->sinkEdge()) {
          std::cerr << std::hex << "jump at 0x" << b->last() << " in " << name << " has an unresolved edge\n";
          ++bad;
        } else if (e->trg_addr() < extent.first || e->trg_addr() >= extent.second) {
          std::cerr << std::hex << "jump at 0x" << b->last() << " in " << name << " has the target 0x"
                    << e->trg_addr() << " outside it\n";
          ++bad;
        } else {
          ++cases;
        }
      }
      if (cases != expected) {
        std::cerr << std::hex << "jump at 0x" << b->last() << std::dec << " in " << name << " has " << cases
                  << " targets in it, expected " << expected << '\n';
        ++bad;
      }
    }
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
