// Check the size the mutator gives to variables that have no type
// information. Such a variable is read and written with that size, and
// without a type the mutator has only the variable's symbol to go by.
//
// The program given on the command line defines globals of known sizes in
// assembly and has no debug information (untypedVariableSize in
// test_binaries). It is opened for rewriting but only its variables are
// looked up; nothing is instrumented and nothing is run.
//
// A variable must have the size its symbol records, whatever that is: 8
// bytes in a 32-bit program, or an array's whole size. A variable whose
// symbol records no size keeps the size of type_Untyped, an int.
//
// Each variable is looked up through the image and through its module; both
// must find it, by any of its names, with the same size.

#include <cstdlib>
#include <iostream>

#include "BPatch.h"
#include "BPatch_binaryEdit.h"
#include "BPatch_image.h"
#include "BPatch_module.h"
#include "BPatch_snippet.h"

namespace {

  struct expected_size {
    char const *name;
    // The size its symbol records; 0 for none.
    unsigned symbol_size;
  };

  expected_size const kVariables[] = {
      {"var1", 1},
      {"var2", 2},
      {"var4", 4},
      {"var8", 8},
      // Two names for one 8-byte variable.
      {"alias8a", 8},
      {"alias8b", 8},
      // shared1 has the label marker1 at its address. The label is a
      // variable of its own and must not hide shared1's size, nor take it.
      {"shared1", 1},
      {"marker1", 0},
      {"array16", 16},
      {"nosize", 0},
      // Two versions of one symbol at one address, 4 and 8 bytes: a lookup
      // by name gives the larger, which is the default version.
      {"versioned", 8},
  };

  unsigned expected(unsigned symbol_size) {
    return symbol_size != 0 ? symbol_size : sizeof(int);
  }

  // The variable BPatch_module::findVariable gives for the name, from the
  // first module that has it.
  BPatch_variableExpr *find_in_modules(BPatch_image *image, char const *name) {
    for (BPatch_module *module : *image->getModules()) {
      if (BPatch_variableExpr *var = module->findVariable(name)) {
        return var;
      }
    }
    return nullptr;
  }

  bool check_size(char const *lookup, expected_size const &v, BPatch_variableExpr *var) {
    if (!var) {
      std::cerr << lookup << " cannot find " << v.name << "\n";
      return false;
    }
    unsigned const want = expected(v.symbol_size);
    if (var->getSize() != want) {
      std::cerr << lookup << ": " << v.name << " has size " << var->getSize() << ", expected "
                << want << "\n";
      return false;
    }
    return true;
  }

}

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "Usage: " << argv[0] << " <program>\n";
    return EXIT_FAILURE;
  }

  BPatch bpatch;
  BPatch_binaryEdit *edit = bpatch.openBinary(argv[1], false);
  if (!edit) {
    std::cerr << "cannot open " << argv[1] << "\n";
    return EXIT_FAILURE;
  }
  BPatch_image *image = edit->getImage();

  bool failed = false;
  for (auto const &v : kVariables) {
    if (!check_size("BPatch_image::findVariable", v, image->findVariable(v.name))) {
      failed = true;
    }
    if (!check_size("BPatch_module::findVariable", v, find_in_modules(image, v.name))) {
      failed = true;
    }
  }
  return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
