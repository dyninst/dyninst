#include <stdint.h>
#include <stdio.h>

/* The shared-library build (FAR_RIP_RELATIVE_SHLIB, -fvisibility=hidden)
 * exports only far_rip_relative_main, which far_rip_relative_host calls: the
 * assembly below reaches the data with RIP-relative accesses, which a shared
 * object can only make to symbols it does not export. */
#if defined(FAR_RIP_RELATIVE_SHLIB)
#define main __attribute__((visibility("default"))) far_rip_relative_main
#endif

long seen_arg7 = -1;
int seen_aligned = -1;

__attribute__((noinline)) long callee(long a1, long a2, long a3, long a4, long a5, long a6,
                                      long a7) {
  /* At -O0 the frame address is the entry %rsp minus 8, which is 16-byte
   * aligned when the call was made with an aligned %rsp. */
  seen_aligned = (uintptr_t)__builtin_frame_address(0) % 16 == 0;
  seen_arg7 = a7;
  return a1 + a2 + a3 + a4 + a5 + a6 + a7;
}

/* far_value and far_fn are initialized, so they are in .data, next to the
 * code. The binary rewriter puts relocated code after the end of .bss, and pad
 * makes that more than 2 GiB past them. Nothing touches pad, so it costs no
 * memory. */
int far_value = 42;
int cas_var = 5;
int mul_var = 6;
long (*far_fn)(long, long, long, long, long, long, long) = callee;
char pad[0xa0000000];

/* far_caller calls far_fn with a RIP-relative indirect call, the seventh
 * argument on the stack and %rsp 16-byte aligned at the call. */
__asm__(".text\n"
        ".globl far_caller\n"
        ".type far_caller, @function\n"
        "far_caller:\n"
        "  push %rbp\n"
        "  mov %rsp, %rbp\n"
        "  mov $1, %edi\n"
        "  mov $2, %esi\n"
        "  mov $3, %edx\n"
        "  mov $4, %ecx\n"
        "  mov $5, %r8d\n"
        "  mov $6, %r9d\n"
        "  sub $8, %rsp\n"
        "  push $7\n"
        "  call *far_fn(%rip)\n"
        "  leave\n"
        "  ret\n"
        ".size far_caller, . - far_caller\n");
long far_caller(void);

int entered = -1;
int seen_value = -1;
int seen_canary[4] = {-1, -1, -1, -1};

#define CANARY(i) (0x11111111 * ((i) + 1))

/* leaf is written in assembly so that it is exactly this under any compiler:
 * it calls nothing and never moves %rsp, keeps CANARY(0..3) in the 16 bytes
 * of red zone just under the stack pointer, and reads far_value with one
 * RIP-relative load. */
__asm__(".text\n"
        ".globl leaf\n"
        ".type leaf, @function\n"
        "leaf:\n"
        "  push %rbp\n"
        "  mov %rsp, %rbp\n"
        "  movl $0x11111111, -0x10(%rbp)\n"
        "  movl $0x22222222, -0xc(%rbp)\n"
        "  movl $0x33333333, -0x8(%rbp)\n"
        "  movl $0x44444444, -0x4(%rbp)\n"
        "  mov far_value(%rip), %eax\n"
        "  mov %eax, seen_value(%rip)\n"
        "  mov -0x10(%rbp), %eax\n"
        "  mov %eax, seen_canary(%rip)\n"
        "  mov -0xc(%rbp), %eax\n"
        "  mov %eax, seen_canary+4(%rip)\n"
        "  mov -0x8(%rbp), %eax\n"
        "  mov %eax, seen_canary+8(%rip)\n"
        "  mov -0x4(%rbp), %eax\n"
        "  mov %eax, seen_canary+12(%rip)\n"
        "  pop %rbp\n"
        "  ret\n"
        ".size leaf, . - leaf\n");
void leaf(void);

int seen_switch[4] = {-1, -1, -1, -1};

/* switch_leaf is a leaf like leaf, but reaches its second half through a
 * PIC jump table. The table holds offsets to the original code, so after
 * relocation the jump lands in the original function body, on the
 * springboard of that block, while the canary is live in the red zone. */
__asm__(".text\n"
        ".globl switch_leaf\n"
        ".type switch_leaf, @function\n"
        "switch_leaf:\n"
        "  push %rbp\n"
        "  mov %rsp, %rbp\n"
        "  movl $0x11111111, -0x10(%rbp)\n"
        "  movl $0x22222222, -0xc(%rbp)\n"
        "  movl $0x33333333, -0x8(%rbp)\n"
        "  movl $0x44444444, -0x4(%rbp)\n"
        "  mov %edi, %edi\n"
        "  cmp $1, %edi\n"
        "  ja .Lswitch_done\n"
        "  lea .Lswitch_table(%rip), %rdx\n"
        "  movslq (%rdx,%rdi,4), %rax\n"
        "  add %rdx, %rax\n"
        "  jmp *%rax\n"
        ".Lswitch_case0:\n"
        "  movl $0, seen_switch(%rip)\n"
        "  jmp .Lswitch_done\n"
        ".Lswitch_case1:\n"
        "  mov -0x10(%rbp), %eax\n"
        "  mov %eax, seen_switch(%rip)\n"
        "  mov -0xc(%rbp), %eax\n"
        "  mov %eax, seen_switch+4(%rip)\n"
        "  mov -0x8(%rbp), %eax\n"
        "  mov %eax, seen_switch+8(%rip)\n"
        "  mov -0x4(%rbp), %eax\n"
        "  mov %eax, seen_switch+12(%rip)\n"
        ".Lswitch_done:\n"
        "  pop %rbp\n"
        "  ret\n"
        ".size switch_leaf, . - switch_leaf\n"
        ".section .rodata\n"
        ".p2align 2\n"
        ".Lswitch_table:\n"
        "  .long .Lswitch_case0 - .Lswitch_table\n"
        "  .long .Lswitch_case1 - .Lswitch_table\n"
        ".text\n");
void switch_leaf(int);

long seen_r11 = -1;

/* r11_caller keeps a value in %r11 across a direct call to r11_callee, which
 * does not write it. GCC does the same at -O2 (-fipa-ra) when it can see that
 * a callee in the same object leaves %r11 alone, so the relocated call must
 * not change %r11 either. r11_callee is local, so the call is direct. */
__asm__(".text\n"
        ".type r11_callee, @function\n"
        "r11_callee:\n"
        "  ret\n"
        ".size r11_callee, . - r11_callee\n"
        ".globl r11_caller\n"
        ".type r11_caller, @function\n"
        "r11_caller:\n"
        "  push %rbp\n"
        "  mov %rsp, %rbp\n"
        "  mov $0x5555, %r11\n"
        "  call r11_callee\n"
        "  mov %r11, seen_r11(%rip)\n"
        "  pop %rbp\n"
        "  ret\n"
        ".size r11_caller, . - r11_caller\n");
void r11_caller(void);

int mul_product = -1;

/* implicit_rax makes far accesses with two instructions that use %rax
 * without naming it: lock cmpxchg compares with and loads %eax, and mull
 * multiplies %eax and writes %edx:%eax. cas_var is 5, so the cmpxchg stores
 * 9; mul_var is 6, so the product is 42. */
__asm__(".text\n"
        ".globl implicit_rax\n"
        ".type implicit_rax, @function\n"
        "implicit_rax:\n"
        "  push %rbp\n"
        "  mov %rsp, %rbp\n"
        "  mov $5, %eax\n"
        "  mov $9, %ecx\n"
        "  lock cmpxchg %ecx, cas_var(%rip)\n"
        "  mov $7, %eax\n"
        "  mull mul_var(%rip)\n"
        "  mov %eax, mul_product(%rip)\n"
        "  pop %rbp\n"
        "  ret\n"
        ".size implicit_rax, . - implicit_rax\n");
void implicit_rax(void);

int main(void) {
  entered = 0;
  leaf();
  long const sum = far_caller();
  switch_leaf(1);
  r11_caller();
  implicit_rax();
  int failed = 0;
  for (int i = 0; i < 4; i++) {
    if (seen_canary[i] != CANARY(i)) {
      fprintf(stderr, "leaf's canary[%d] was overwritten: %#x, not %#x\n", i, seen_canary[i],
              CANARY(i));
      failed = 1;
    }
  }
  if (seen_value != 42) {
    fprintf(stderr, "leaf read far_value as %d, not 42\n", seen_value);
    failed = 1;
  }
  if (seen_arg7 != 7 || !seen_aligned || sum != 28) {
    fprintf(stderr,
            "callee got a seventh argument of %ld, not 7, ran with %s stack and returned "
            "%ld, not 28\n",
            seen_arg7, seen_aligned ? "an aligned" : "a misaligned", sum);
    failed = 1;
  }
  for (int i = 0; i < 4; i++) {
    if (seen_switch[i] != CANARY(i)) {
      fprintf(stderr, "switch_leaf's canary[%d] was overwritten: %#x, not %#x\n", i,
              seen_switch[i], CANARY(i));
      failed = 1;
    }
  }
  if (seen_r11 != 0x5555) {
    fprintf(stderr, "r11_caller's %%r11 was %#lx after the call, not 0x5555\n", seen_r11);
    failed = 1;
  }
  if (cas_var != 9) {
    fprintf(stderr, "lock cmpxchg left cas_var at %d, not 9\n", cas_var);
    failed = 1;
  }
  if (mul_product != 42) {
    fprintf(stderr, "mull gave %d, not 42\n", mul_product);
    failed = 1;
  }
  if (entered != 5) {
    fprintf(stderr,
            "the entry snippets of leaf, far_caller, switch_leaf, r11_caller and implicit_rax "
            "ran %d times, not 5\n",
            entered);
    failed = 1;
  }
  return failed;
}
