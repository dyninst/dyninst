#include <stdio.h>

// GCC's interprocedural register allocation (-fipa-ra, on at -O2) lets a
// caller keep a value in a caller-saved register across a call when it can
// see that the called function never writes that register. ipa_ra inserts a
// call to clobber, which overwrites every caller-saved GPR and every %xmm
// register as the ABI allows, at these points:
//
//   - the entry of bump_static, bump_hidden and bump_global, which only
//     increment a counter: their callers keep their six arguments in
//     %rdi-%r9 across the call;
//   - just before the call to bump in keep_static and keep_global, which
//     keep eight values across that call. A call reads the six argument
//     registers, so liveness keeps those live and they are saved even without
//     the fix; GCC keeps the other values in registers a call doesn't read,
//     such as %r11;
//   - just before the call to bump in keep_fp_before, at the entry of bump_fp
//     (a leaf, called by keep_fp_leaf) and at the entry of relay (which calls
//     bump, called by keep_fp_relay). Each keep_fp_* function keeps sixteen
//     doubles in %xmm0-%xmm15 across its call.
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
                   "mov $-1, %%r11\n\t"
                   "pcmpeqd %%xmm0, %%xmm0\n\t"
                   "pcmpeqd %%xmm1, %%xmm1\n\t"
                   "pcmpeqd %%xmm2, %%xmm2\n\t"
                   "pcmpeqd %%xmm3, %%xmm3\n\t"
                   "pcmpeqd %%xmm4, %%xmm4\n\t"
                   "pcmpeqd %%xmm5, %%xmm5\n\t"
                   "pcmpeqd %%xmm6, %%xmm6\n\t"
                   "pcmpeqd %%xmm7, %%xmm7\n\t"
                   "pcmpeqd %%xmm8, %%xmm8\n\t"
                   "pcmpeqd %%xmm9, %%xmm9\n\t"
                   "pcmpeqd %%xmm10, %%xmm10\n\t"
                   "pcmpeqd %%xmm11, %%xmm11\n\t"
                   "pcmpeqd %%xmm12, %%xmm12\n\t"
                   "pcmpeqd %%xmm13, %%xmm13\n\t"
                   "pcmpeqd %%xmm14, %%xmm14\n\t"
                   "pcmpeqd %%xmm15, %%xmm15"
                   :
                   :
                   : "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "xmm0",
                     "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8", "xmm9",
                     "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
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
static NOT_INLINED void bump_fp(void) { counter++; }
// The increment after the call keeps GCC from making it a tail jump.
static NOT_INLINED void relay(void) {
  bump();
  counter++;
}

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

#define LOAD16(p)                                                                    \
  double const a0 = (p)[0], a1 = (p)[1], a2 = (p)[2], a3 = (p)[3], a4 = (p)[4];      \
  double const a5 = (p)[5], a6 = (p)[6], a7 = (p)[7], a8 = (p)[8], a9 = (p)[9];      \
  double const a10 = (p)[10], a11 = (p)[11], a12 = (p)[12], a13 = (p)[13];           \
  double const a14 = (p)[14], a15 = (p)[15]
#define SUM16                                                                        \
  (a0 + 2 * a1 + 3 * a2 + 4 * a3 + 5 * a4 + 6 * a5 + 7 * a6 + 8 * a7 + 9 * a8 +      \
   10 * a9 + 11 * a10 + 12 * a11 + 13 * a12 + 14 * a13 + 15 * a14 + 16 * a15)

// Instrumented just before the call to bump.
static NOT_INLINED double keep_fp_before(double const *p) {
  LOAD16(p);
  bump();
  return SUM16;
}
// bump_fp is instrumented at its entry.
static NOT_INLINED double keep_fp_leaf(double const *p) {
  LOAD16(p);
  bump_fp();
  return SUM16;
}
// relay is instrumented at its entry.
static NOT_INLINED double keep_fp_relay(double const *p) {
  LOAD16(p);
  relay();
  return SUM16;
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

// The sums are small integers, so an intact sum is exact; a NaN fails both
// comparisons.
static void check_fp(char const *name, double got, double want) {
  if (!(got >= want && got <= want)) {
    fprintf(stderr, "%s returned %g, expected %g\n", name, got, want);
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

  double want16 = 0;
  for (int i = 0; i < 16; i++) want16 += (i + 1) * (double)(1 + i);
  double q[16];
  for (int i = 0; i < 16; i++) q[i] = input + i;
  check_fp("keep_fp_before", keep_fp_before(q), want16);
  for (int i = 0; i < 16; i++) q[i] = input + i;
  check_fp("keep_fp_leaf", keep_fp_leaf(q), want16);
  for (int i = 0; i < 16; i++) q[i] = input + i;
  check_fp("keep_fp_relay", keep_fp_relay(q), want16);

  // relay increments it twice.
  if (counter != 9) {
    fprintf(stderr, "counter is %ld, expected 9\n", counter);
    failed = 1;
  }
  return failed;
}
