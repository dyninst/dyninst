// A static program the test rewrites. The rewrite links added.c's archive into
// it and calls added_check at the entry of main; added_check reports through
// record. main returns 0 only if added_check ran and saw the environment
// variable the test set.

#include <stdlib.h>

static volatile int seen = 0;

__attribute__((noinline, used)) void record(int ok) { seen = ok ? 1 : 2; }

int main(void) {
  // Keep getenv in the program, so the added archive's call resolves to it.
  char const *volatile keep = getenv("HOME");
  (void)keep;
  return seen == 1 ? 0 : 1;
}
