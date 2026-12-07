#include "BPatch.h"
#include "BPatch_binaryEdit.h"
#include "BPatch_function.h"
#include "BPatch_image.h"
#include "BPatch_point.h"
#include "BPatch_snippet.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

// A ppc conditional return (beqlr, bdnzlr) is a function exit. Exit
// instrumentation turns it into a conditional branch to the instrumentation,
// which ends in an unconditional return; the not-taken path goes on to the
// next instruction. bdnzlr decrements CTR, so the condition must be tested
// only once.
//
// The test instruments both exits of each function with a call whose argument
// no function returns, rewrites the mutatee, and runs the output, which takes
// both paths of each function and checks the results and the number of exits.
// Exit instrumentation must keep the return value (r3) across the call.

namespace {

  BPatch_function *find_function(BPatch_image *image, char const *name) {
    std::vector<BPatch_function *> funcs;
    image->findFunction(name, funcs);
    if (funcs.size() != 1) {
      std::cerr << "Expected one function '" << name << "', found " << funcs.size() << '\n';
      return nullptr;
    }
    return funcs[0];
  }

  bool instrument_exits(BPatch_binaryEdit *app, BPatch_image *image, BPatch_function *exited, char const *name,
                        int id) {
    BPatch_function *f = find_function(image, name);
    if (!f) {
      return false;
    }
    std::vector<BPatch_point *> *points = f->findPoint(BPatch_exit);
    if (!points || points->size() != 2) {
      std::cerr << "Expected 2 exit points in " << name << ", found " << (points ? points->size() : 0) << '\n';
      return false;
    }
    BPatch_constExpr which{id};
    std::vector<BPatch_snippet *> args{&which};
    BPatch_funcCallExpr call{*exited, args};
    if (!app->insertSnippet(call, *points)) {
      std::cerr << "insertSnippet failed for " << name << '\n';
      return false;
    }
    return true;
  }

}

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "Usage: " << argv[0] << " <mutatee> <RT library directory>\n";
    return EXIT_FAILURE;
  }
  std::string const output = "condReturnExit_mutatee.rewritten";

  BPatch bpatch;
  BPatch_binaryEdit *app = bpatch.openBinary(argv[1], false);
  if (!app) {
    std::cerr << "Unable to open '" << argv[1] << "'\n";
    return EXIT_FAILURE;
  }
  BPatch_image *image = app->getImage();
  BPatch_function *exited = find_function(image, "exited");
  if (!exited || !instrument_exits(app, image, exited, "f_beqlr", 100) ||
      !instrument_exits(app, image, exited, "f_bdnzlr", 101)) {
    return EXIT_FAILURE;
  }
  if (!app->writeFile(output.c_str())) {
    std::cerr << "writeFile failed\n";
    return EXIT_FAILURE;
  }

  // The rewritten mutatee needs the RT library.
  std::string const command = "LD_LIBRARY_PATH='" + std::string{argv[2]} + "' ./" + output;
  int const status = std::system(command.c_str());
  if (status != 0) {
    std::cerr << "'" << command << "' failed with status " << status << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
