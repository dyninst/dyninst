// A BPatch_field can be constructed without a SymtabAPI::Field; the default
// argument is NULL.
#include "BPatch_type.h"

#include <cstdlib>

int main() {
  BPatch_field field;
  (void)field;
  return EXIT_SUCCESS;
}
