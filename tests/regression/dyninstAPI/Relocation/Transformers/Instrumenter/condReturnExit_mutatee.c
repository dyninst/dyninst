#include <stdlib.h>

// The mutator inserts a call to exited(<function>) at each exit of f_beqlr and
// f_bdnzlr. Each has two exits: a conditional return and a blr. main takes
// both paths of each and checks the results and the calls.

static int exits[2];

__attribute__((noinline, used)) void exited(int which) {
  if (which == 0 || which == 1) ++exits[which];
}

long f_beqlr(long x);   // returns 1 if x == 0, else 2
long f_bdnzlr(long n);  // returns 1 if n - 1 != 0, else 2

__asm__(
  "  .text\n"
  "  .globl f_beqlr\n"
  "  .type f_beqlr, @function\n"
  "f_beqlr:\n"
  "  cmpdi 7, 3, 0\n"
  "  li 3, 1\n"
  "  beqlr 7\n"
  "  li 3, 2\n"
  "  blr\n"
  "  .size f_beqlr, .-f_beqlr\n"
  "  .globl f_bdnzlr\n"
  "  .type f_bdnzlr, @function\n"
  "f_bdnzlr:\n"
  "  mtctr 3\n"
  "  li 3, 1\n"
  "  bdnzlr\n"
  "  li 3, 2\n"
  "  blr\n"
  "  .size f_bdnzlr, .-f_bdnzlr\n");

int main(void) {
  int ok = 1;
  ok &= f_beqlr(0) == 1;   // the conditional return is taken
  ok &= f_beqlr(5) == 2;   // it falls through
  ok &= f_bdnzlr(2) == 1;  // CTR becomes 1: taken
  ok &= f_bdnzlr(1) == 2;  // CTR becomes 0: falls through
  ok &= exits[0] == 2 && exits[1] == 2;
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
