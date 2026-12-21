#include <stdint.h>
#include <stdio.h>

// const_store_size rewrites this program so that store_point begins with
// inserted code that does
//
//   var1 = VALUE1; var2 = VALUE2; var4 = VALUE4; var8 = VALUE8;
//
// and main checks every variable and that the guard after each is untouched.
//
// The variables are defined in assembly, so that each is directly followed by
// its guard. The mutator gives each a type of its size.

// Must match the .fill directives below.
#define GUARD_BYTE 0xa5
#define GUARD_SIZE 8

// The block restores the section it was entered in: at -O0 GCC emits the file
// in source order and does not know that the block changed section.
__asm__(".pushsection .data\n"
        ".balign 8\n"
        ".globl var1\n"
        ".type var1, %object\n"
        ".size var1, 1\n"
        "var1: .byte 0xee\n"
        ".globl guard1\n"
        "guard1: .fill 8, 1, 0xa5\n"
        ".balign 8\n"
        ".globl var2\n"
        ".type var2, %object\n"
        ".size var2, 2\n"
        "var2: .2byte 0xeeee\n"
        ".globl guard2\n"
        "guard2: .fill 8, 1, 0xa5\n"
        ".balign 8\n"
        ".globl var4\n"
        ".type var4, %object\n"
        ".size var4, 4\n"
        "var4: .4byte 0xeeeeeeee\n"
        ".globl guard4\n"
        "guard4: .fill 8, 1, 0xa5\n"
        ".balign 8\n"
        ".globl var8\n"
        ".type var8, %object\n"
        ".size var8, 8\n"
        "var8: .8byte 0xeeeeeeeeeeeeeeee\n"
        ".globl guard8\n"
        "guard8: .fill 8, 1, 0xa5\n"
        ".popsection\n");

extern volatile uint8_t var1;
extern volatile uint16_t var2;
extern volatile uint32_t var4;
extern volatile uint64_t var8;
extern volatile unsigned char guard1[GUARD_SIZE];
extern volatile unsigned char guard2[GUARD_SIZE];
extern volatile unsigned char guard4[GUARD_SIZE];
extern volatile unsigned char guard8[GUARD_SIZE];

// Must match the mutator's values. Every byte differs from the initial 0xee.
#define VALUE1 0x81u
#define VALUE2 0x8283u
#define VALUE4 0x84858687u
#define VALUE8 0x88898a8b8c8d8e8full

// The inserted code goes at store_point's entry. It must stay a real call, so
// it has a side effect and is not inlined or cloned; 'used' keeps it under LTO.
#if defined(__GNUC__) && !defined(__clang__)
#  define INSTRUMENTED __attribute__((noinline, noclone, used))
#else
#  define INSTRUMENTED __attribute__((noinline, used))
#endif

volatile int store_point_calls = 0;

INSTRUMENTED void store_point(void) { store_point_calls++; }

static int check(char const *name, uint64_t got, uint64_t expected) {
  if(got != expected) {
    fprintf(stderr, "%s is 0x%llx, expected 0x%llx\n", name, (unsigned long long)got,
            (unsigned long long)expected);
    return 1;
  }
  return 0;
}

static int check_guard(char const *name, volatile unsigned char *guard) {
  for(int i = 0; i < GUARD_SIZE; i++) {
    if(guard[i] != GUARD_BYTE) {
      fprintf(stderr, "%s[%d] is 0x%x, expected 0x%x\n", name, i, guard[i], GUARD_BYTE);
      return 1;
    }
  }
  return 0;
}

int main(void) {
  store_point();

  int failed = 0;
  failed |= check("var1", var1, VALUE1);
  failed |= check_guard("guard1", guard1);
  failed |= check("var2", var2, VALUE2);
  failed |= check_guard("guard2", guard2);
  failed |= check("var4", var4, VALUE4);
  failed |= check_guard("guard4", guard4);
  // The mutator stores to var8 only where a long holds 8 bytes.
  if(sizeof(long) >= 8) {
    failed |= check("var8", var8, VALUE8);
    failed |= check_guard("guard8", guard8);
  }
  return failed;
}
