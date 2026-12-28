#include <stdio.h>

// GCC's interprocedural register allocation (-fipa-ra, on at -O2) lets a
// caller keep a value in a caller-saved register across a call when it can
// see that the called function never writes that register. ipa_ra inserts a
// call to clobber, which overwrites every caller-saved register as the ABI
// allows, at two kinds of points:
//
//   - the entry of bump_static, bump_hidden and bump_global, which only
//     increment a counter: their callers keep their six arguments in
//     %rdi-%r9 across the call;
//   - just before the call to bump in keep_static and keep_global, which
//     keep eight values across that call. A call reads the six argument
//     registers, so liveness keeps those live and they are saved even without
//     the fix; GCC keeps the other values in registers a call doesn't read,
//     such as %r11.
//
// Every function returns a sum that uses its values after the call; main
// checks every sum. main reads input again before each call, so that one case
// that goes wrong cannot make the next one fail.

volatile long counter = 0;

// The inserted calls go here.
void clobber(void) {
  __asm__ volatile("mov $-1, %%rax\n\t"
                   "mov $-1, %%rcx\n\t"
                   "mov $-1, %%rdx\n\t"
                   "mov $-1, %%rsi\n\t"
                   "mov $-1, %%rdi\n\t"
                   "mov $-1, %%r8\n\t"
                   "mov $-1, %%r9\n\t"
                   "mov $-1, %%r10\n\t"
                   "mov $-1, %%r11"
                   :
                   :
                   : "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11");
}

// noclone: a clone (.constprop, .isra) would change how the functions are
// called.  Clang has no noclone attribute.
#ifdef __has_attribute
#  if __has_attribute(noclone)
#    define NOT_INLINED __attribute__((noinline, noclone))
#  endif
#endif
#ifndef NOT_INLINED
#  define NOT_INLINED __attribute__((noinline))
#endif

static NOT_INLINED void bump_static(void) { counter++; }
__attribute__((visibility("hidden"))) NOT_INLINED void bump_hidden(void) { counter++; }
NOT_INLINED void bump_global(void) { counter++; }
static NOT_INLINED void bump(void) { counter++; }

#define SUM(a, b, c, d, e, f) ((a) + 2 * (b) + 3 * (c) + 4 * (d) + 5 * (e) + 6 * (f))

// Instrumented at the entry of the function each one calls.
static NOT_INLINED long call_static(long a, long b, long c, long d, long e, long f) {
  bump_static();
  return SUM(a, b, c, d, e, f);
}
static NOT_INLINED long call_hidden(long a, long b, long c, long d, long e, long f) {
  bump_hidden();
  return SUM(a, b, c, d, e, f);
}
static NOT_INLINED long call_global(long a, long b, long c, long d, long e, long f) {
  bump_global();
  return SUM(a, b, c, d, e, f);
}

#define SUM8(p) (SUM((p)[0], (p)[1], (p)[2], (p)[3], (p)[4], (p)[5]) + 7 * (p)[6] + 8 * (p)[7])

// Instrumented just before their call to bump.
static NOT_INLINED long keep_static(long const *p) {
  long const a = p[0], b = p[1], c = p[2], d = p[3];
  long const e = p[4], f = p[5], g = p[6], h = p[7];
  bump();
  return SUM(a, b, c, d, e, f) + 7 * g + 8 * h;
}
NOT_INLINED long keep_global(long const *p) {
  long const a = p[0], b = p[1], c = p[2], d = p[3];
  long const e = p[4], f = p[5], g = p[6], h = p[7];
  bump();
  return SUM(a, b, c, d, e, f) + 7 * g + 8 * h;
}

// Not foldable into main.
volatile long input = 1;

static int failed = 0;

static void check(char const *name, long got, long want) {
  if (got != want) {
    fprintf(stderr, "%s returned %ld, expected %ld\n", name, got, want);
    failed = 1;
  }
}

// The six arguments of the call_* functions, read from input each time.
#define ARGS6 input, input + 1, input + 2, input + 3, input + 4, input + 5

int main(void) {
  long const want6 = SUM(1, 2, 3, 4, 5, 6);
  check("call_static", call_static(ARGS6), want6);
  check("call_hidden", call_hidden(ARGS6), want6);
  check("call_global", call_global(ARGS6), want6);

  long const want8 = SUM8(((long const[]){1, 2, 3, 4, 5, 6, 7, 8}));
  long p[8];
  for (int i = 0; i < 8; i++) p[i] = input + i;
  check("keep_static", keep_static(p), want8);
  for (int i = 0; i < 8; i++) p[i] = input + i;
  check("keep_global", keep_global(p), want8);

  if (counter != 5) {
    fprintf(stderr, "counter is %ld, expected 5\n", counter);
    failed = 1;
  }
  return failed;
}
