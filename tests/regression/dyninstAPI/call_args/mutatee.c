#include <stdio.h>

// main calls f1, f2 and f3 once each, in that order. call_args rewrites this
// program so that each of them begins with inserted code that calls the
// functions below:
//
//   f1(x):
//     [inserted]       expect_four(1, ...); expect_four(2, ...);
//                      kept_minus_double = KEPT - record_and_double(x, KEPT);
//     [original code]  return x + 1;
//   f2(x, y):
//     [inserted]       expect_four(3, ...); expect_four(4, ...);
//                      reused_minus_triple = REUSED - record_and_triple(PLAIN, REUSED);
//     [original code]  return x * y;
//   f3(x, y, z):
//     [inserted]       expect_four(5, ...); expect_four(6, ...);
//     [original code]  return x - y + z;
//
// The called functions record what they receive, and main checks it. The
// inserted code stores its results in globals, the only way the program can
// see them; each difference also checks the called function's return value.

// expect_four: six calls with four arguments each.
#define NUM_CALLS 6

volatile int calls_run = 0;
volatile int calls_wrong = 0;

// The mutator passes (call_number, call_number + 0x100, call_number + 0x200,
// call_number + 0x300).
void expect_four(long call_number, long a, long b, long c) {
  calls_run++;
  if(a != call_number + 0x100 || b != call_number + 0x200 || c != call_number + 0x300) {
    fprintf(stderr, "call %ld got (%ld, 0x%lx, 0x%lx, 0x%lx)\n", call_number, call_number,
            (unsigned long)a, (unsigned long)b, (unsigned long)c);
    calls_wrong++;
  }
}

// record_and_double: a value kept in a register across the call.

// The left operand of the subtraction; it stays in a register while
// record_and_double runs.
#define KEPT 0x0040000000000007L

volatile long got_param = -1;
volatile long got_kept = -1;
volatile long kept_minus_double = -1;

long record_and_double(long param, long kept) {
  got_param = param;
  got_kept = kept;
  return param * 2;
}

// record_and_triple: one snippet used both outside the call and as its argument.

// REUSED is a single snippet object, used as the left operand of the
// subtraction and as record_and_triple's second argument. PLAIN is an ordinary
// first argument.
#define REUSED 0x1234L
#define PLAIN 7L

volatile long got_plain = -1;
volatile long got_reused = -1;
volatile long reused_minus_triple = -1;

long record_and_triple(long plain, long reused) {
  got_plain = plain;
  got_reused = reused;
  return plain * 3;
}

// GCC's interprocedural register allocation lets main keep values in
// caller-saved registers across calls to functions it knows leave them alone.
// The inserted calls clobber those registers, as the ABI allows, so keep GCC
// to the ABI here. GCC has 'noipa' since version 8; before that, the functions
// are kept out of line and CMakeLists.txt builds this file with -fno-ipa-ra.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 8
#  define NOT_INLINED __attribute__((noipa))
#elif defined(__GNUC__) && !defined(__clang__)
#  define NOT_INLINED __attribute__((noinline, noclone))
#else
#  define NOT_INLINED __attribute__((noinline))
#endif

NOT_INLINED long f1(long x) { return x + 1; }
NOT_INLINED long f2(long x, long y) { return x * y; }
NOT_INLINED long f3(long x, long y, long z) { return x - y + z; }

// Not foldable into main, so the functions keep real calls.
volatile long input = 5;

int main(void) {
  long const r1 = f1(input);
  long const r2 = f2(input, input);
  long const r3 = f3(input, input, input);
  long const r = r1 + r2 + r3;
  if(r != 6 + 25 + 5) {
    fprintf(stderr, "the instrumented functions returned %ld, expected 36\n", r);
    return 1;
  }
  if(got_param != input || got_kept != KEPT) {
    fprintf(stderr, "record_and_double got (%ld, 0x%lx), expected (%ld, 0x%lx)\n", got_param,
            (unsigned long)got_kept, input, (unsigned long)KEPT);
    return 1;
  }
  if(kept_minus_double != KEPT - 2 * input) {
    fprintf(stderr, "the snippet at f1 computed 0x%lx, expected 0x%lx\n",
            (unsigned long)kept_minus_double, (unsigned long)(KEPT - 2 * input));
    return 1;
  }
  if(got_plain != PLAIN || got_reused != REUSED) {
    fprintf(stderr, "record_and_triple got (%ld, 0x%lx), expected (%ld, 0x%lx)\n", got_plain,
            (unsigned long)got_reused, PLAIN, (unsigned long)REUSED);
    return 1;
  }
  if(reused_minus_triple != REUSED - 3 * PLAIN) {
    fprintf(stderr, "the snippet at f2 computed 0x%lx, expected 0x%lx\n",
            (unsigned long)reused_minus_triple, (unsigned long)(REUSED - 3 * PLAIN));
    return 1;
  }
  if(calls_run != NUM_CALLS || calls_wrong != 0) {
    fprintf(stderr, "expect_four ran %d times, expected %d; %d calls had wrong arguments\n",
            calls_run, NUM_CALLS, calls_wrong);
    return 1;
  }
  return 0;
}
