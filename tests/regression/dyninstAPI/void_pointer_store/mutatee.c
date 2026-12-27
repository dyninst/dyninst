// Run after void_pointer_store has inserted, at the entry of main,
//
//   *pointer = source;
//   loaded = *pointer;
//
// where the tool has given 'pointer' the type 'void *'. Both accesses must
// move a whole address-sized value: SOURCE has bits set in every byte, so an
// access that moves nothing, or only the low four bytes, is seen.
//
// main reads every variable through a volatile type, so that it reads them
// when it runs, after the inserted code, and so that none of them is removed.

#include <stdio.h>

#define SOURCE (-0x0102030405060708L)

volatile long source = SOURCE;
long cell = 0;
volatile long loaded = 0;
void *volatile pointer = &cell;

int main(void) {
  int failed = 0;
  long const stored = *(volatile long *)&cell;
  if(pointer != &cell) {
    fprintf(stderr, "pointer does not point to cell\n");
    failed = 1;
  }
  if(stored != SOURCE) {
    fprintf(stderr, "*pointer = source stored 0x%lx, expected 0x%lx\n", (unsigned long)stored,
            (unsigned long)SOURCE);
    failed = 1;
  }
  if(loaded != SOURCE) {
    fprintf(stderr, "loaded = *pointer loaded 0x%lx, expected 0x%lx\n", (unsigned long)loaded,
            (unsigned long)SOURCE);
    failed = 1;
  }
  return failed;
}
