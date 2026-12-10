#include <cstdlib>
#include <iostream>
#include <vector>

#include "BPatch.h"
#include "BPatch_binaryEdit.h"
#include "BPatch_function.h"
#include "BPatch_image.h"

/*
 * A function that contains an instruction only Zydis could decode (entry ID e_undecoded) can't be
 * instrumented: the instruction has no operands, so relocation can't tell whether it uses a
 * PC-relative address.  libzydis_unknown_insn.so's past_unknown has two such instructions; the
 * function after it has none and stays instrumentable.
 */
int main(int argc, char **argv)
{
  if (argc != 2)  {
    std::cerr << "Usage " << argv[0] << ": file\n";
    return EXIT_FAILURE;
  }

  BPatch bpatch{};
  BPatch_binaryEdit *app{bpatch.openBinary(argv[1], false)};
  if (app == nullptr)  {
    std::cerr << "could not open " << argv[1] << '\n';
    return EXIT_FAILURE;
  }
  BPatch_image *image{app->getImage()};

  int bad{0};
  struct expect {
    char const *name;
    bool instrumentable;
  };
  for (expect const e : {expect{"past_unknown", false}, expect{"after", true}})  {
    std::vector<BPatch_function *> funcs{};
    image->findFunction(e.name, funcs, false, true, true);
    if (funcs.size() != 1)  {
      std::cerr << e.name << ": found " << funcs.size() << " functions, expected 1\n";
      ++bad;
      continue;
    }
    if (funcs[0]->isInstrumentable() != e.instrumentable)  {
      std::cerr << e.name << ": " << (e.instrumentable ? "not instrumentable" : "instrumentable")
                << ", expected " << (e.instrumentable ? "instrumentable" : "not instrumentable") << '\n';
      ++bad;
    }
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
