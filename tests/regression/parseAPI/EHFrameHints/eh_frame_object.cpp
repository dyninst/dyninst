/*
 * An object file yields no function ranges from .eh_frame.
 *
 * Until the linker applies the relocations of .eh_frame, the initial location
 * of each FDE holds whatever the target leaves there: zero with RELA on
 * x86_64, the addend (the function's offset in its section) with REL on i386.
 * Decoded as if it were final, that gives addresses where no function starts.
 *
 * Usage: eh_frame_object <object file>
 */
#include "Region.h"
#include "Symtab.h"

#include <cstdio>
#include <cstdlib>

namespace st = Dyninst::SymtabAPI;

int main(int argc, char **argv) {
  if (argc != 2) {
    std::fprintf(stderr, "Usage: %s <object file>\n", argv[0]);
    return EXIT_FAILURE;
  }
  char const *object{argv[1]};

  st::Symtab *symtab{nullptr};
  if (!st::Symtab::openFile(symtab, object)) {
    std::fprintf(stderr, "Unable to open %s\n", object);
    return EXIT_FAILURE;
  }

  // Without these, the check below would not show what it claims.
  if (!symtab->isUnlinkedObjectFile()) {
    std::fprintf(stderr, "%s is not an object file\n", object);
    return EXIT_FAILURE;
  }
  st::Region *eh_frame{nullptr};
  if (!symtab->findRegion(eh_frame, ".eh_frame") || eh_frame->getDiskSize() == 0) {
    std::fprintf(stderr, "%s has no .eh_frame\n", object);
    return EXIT_FAILURE;
  }

  auto const ranges{symtab->getEHFrameRanges()};
  for (auto const &range : ranges) {
    std::fprintf(stderr, "Unexpected range [%lx, %lx)\n", range.first, range.second);
  }
  return ranges.empty() ? EXIT_SUCCESS : EXIT_FAILURE;
}
