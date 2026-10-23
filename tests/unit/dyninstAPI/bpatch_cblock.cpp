// BPatch_cblock::getComponents returns one BPatch_field for each field of
// the common block, in a vector the cblock owns, the same on every call.
#include "BPatch_type.h"
#include "Function.h"
#include "Symbol.h"
#include "Type.h"

#include <boost/make_shared.hpp>
#include <cstdlib>
#include <iostream>

namespace st = Dyninst::SymtabAPI;

int main() {
  // endCommonBlock adds a local variable for each field to the function
  // of the symbol it is given.
  st::Symbol sym;
  st::Function func{&sym};
  sym.setFunction(&func);

  auto intType = boost::make_shared<st::typeScalar>(1, 4, "int", true);
  st::typeCommon common{"blk"};
  common.beginCommonBlock();
  common.addField("a", intType, 0);
  common.addField("b", intType, 4);
  common.endCommonBlock(&sym, nullptr);

  auto *cblocks = common.getCblocks();
  if (cblocks->size() != 1) {
    std::cerr << "expected 1 common block, got " << cblocks->size() << '\n';
    return EXIT_FAILURE;
  }

  BPatch_cblock cblock{(*cblocks)[0]};
  auto const *first{cblock.getComponents()};
  auto const *second{cblock.getComponents()};

  if (first->size() != 2) {
    std::cerr << "expected 2 fields, got " << first->size() << '\n';
    return EXIT_FAILURE;
  }
  if (first != second) {
    std::cerr << "getComponents returned different vectors\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
