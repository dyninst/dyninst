/*
 * The parser creates and finalizes the hint functions in the order of
 * CodeSource::hints(). Check that a SymtabCodeSource lists its hints in
 * ascending address order, whatever the order of the functions in the
 * Symtab and of the threads that collect them.
 *
 * Usage: hint_order <binary>
 */
#include "CodeSource.h"

#include <cstdio>
#include <cstdlib>

namespace pa = Dyninst::ParseAPI;

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: %s <binary>\n", argv[0]);
    return EXIT_FAILURE;
  }

  pa::SymtabCodeSource scs{argv[1]};
  auto const &hints{scs.hints()};

  // A handful of hints could be in order by chance.
  if (hints.size() < 100) {
    fprintf(stderr, "Only %zu hints in '%s'\n", hints.size(), argv[1]);
    return EXIT_FAILURE;
  }

  for (size_t i = 1; i < hints.size(); ++i) {
    if (hints[i]._addr < hints[i - 1]._addr) {
      fprintf(stderr, "Hint %zu (%s at %lx) follows hint %zu (%s at %lx)\n", i,
              hints[i]._name.c_str(), hints[i]._addr, i - 1,
              hints[i - 1]._name.c_str(), hints[i - 1]._addr);
      return EXIT_FAILURE;
    }
  }

  printf("%zu hints in ascending address order\n", hints.size());
  return EXIT_SUCCESS;
}
