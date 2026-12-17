// Linked into the static program by the rewriter. Both calls leave this object
// for a function of the program: getenv is the program's libc, record is in
// mutatee.c.

#include <stdlib.h>

void record(int ok);

void added_check(void) {
  char const *v = getenv("DYNINST_STATIC_ADDED_CALL");
  record(v != NULL && v[0] == 'o' && v[1] == 'k' && v[2] == '\0');
}
