/*
 * An FDE whose first rules, after one byte of code, describe a frame larger
 * than that byte can build does not start a function.
 *
 * In the library, cold_part is what GCC 8 emits for a part of a function that
 * only an exception handler enters: a one-byte nop, then a CFA offset one
 * stack slot larger than a function's first byte can leave. pushes_first is a
 * function whose first byte pushes a register, the largest offset a function
 * can have there. cold_part_fp is like cold_part, but its CFA is based on the
 * frame pointer, which no single byte at an entry can set up.
 * Symtab::getEHFrameRanges must report pushes_first and neither cold part.
 *
 * Usage: eh_frame_cold <library>
 */
#include "Symbol.h"
#include "Symtab.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace st = Dyninst::SymtabAPI;

namespace {

struct test_case {
  char const *symbol;
  bool expect_range;
};

}

int main(int argc, char **argv) {
  if (argc != 2) {
    std::fprintf(stderr, "Usage: %s <library>\n", argv[0]);
    return EXIT_FAILURE;
  }
  char const *library{argv[1]};

  st::Symtab *symtab{nullptr};
  if (!st::Symtab::openFile(symtab, library)) {
    std::fprintf(stderr, "Unable to open %s\n", library);
    return EXIT_FAILURE;
  }
  auto const ranges{symtab->getEHFrameRanges()};

  std::vector<test_case> const tests{
      {"pushes_first", true},
      {"cold_part", false},
      {"cold_part_fp", false},
  };
  bool ok{true};
  for (auto const &test : tests) {
    std::vector<st::Symbol *> symbols;
    if (!symtab->findSymbol(symbols, test.symbol) || symbols.size() != 1) {
      std::fprintf(stderr, "%s: not exactly one symbol\n", test.symbol);
      ok = false;
      continue;
    }
    Dyninst::Address const start{symbols[0]->getOffset()};
    bool const has_range{std::any_of(ranges.begin(), ranges.end(), [start](st::AddressRange const &range) {
      return range.first == start;
    })};
    if (has_range != test.expect_range) {
      std::fprintf(stderr, "%s: a range %s at %lx\n", test.symbol,
                   has_range ? "unexpectedly starts" : "does not start", start);
      ok = false;
    }
  }
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
