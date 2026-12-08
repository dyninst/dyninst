/*
 * x86_64 functions for liveness_x86_64. They are written in assembly so the
 * instructions are exactly the ones the test checks, and they are never
 * called: the test only parses this program.
 */

__asm__(
    ".text\n"

    // int 0x80 takes its arguments in ebx, ecx, edx, ...: rcx must be live
    // before it, although neither `syscall` nor the return reads it.
    ".globl liveness_int80\n"
    ".type liveness_int80, @function\n"
    "liveness_int80:\n"
    "  lea 0(%rip), %rcx\n"
    "  mov $14, %edx\n"
    "  mov $1, %ebx\n"
    "  mov $4, %eax\n"
    "  int $0x80\n"
    "  ret\n"
    ".size liveness_int80, .-liveness_int80\n"

    // syscall reads rax and rdi, and clobbers rcx without reading it.
    ".globl liveness_syscall\n"
    ".type liveness_syscall, @function\n"
    "liveness_syscall:\n"
    "  mov $0, %edi\n"
    "  mov $60, %eax\n"
    "  mov $5, %ecx\n"
    "  syscall\n"
    "  ret\n"
    ".size liveness_syscall, .-liveness_syscall\n"

    // int3 traps to a debugger, which may read any register.
    ".globl liveness_int3\n"
    ".type liveness_int3, @function\n"
    "liveness_int3:\n"
    "  mov $5, %ecx\n"
    "  int3\n"
    "  ret\n"
    ".size liveness_int3, .-liveness_int3\n"

    // A byte write keeps the rest of rsi, so rsi is live before it; a 32-bit
    // write zero-extends and kills it.
    ".globl liveness_partial\n"
    ".type liveness_partial, @function\n"
    "liveness_partial:\n"
    "  mov $0, %esi\n"
    "  movb $1, %sil\n"
    "  mov %rsi, %rax\n"
    "  ret\n"
    ".size liveness_partial, .-liveness_partial\n"

    // A write to mm3 replaces only part of st3, so it is also a read.
    ".globl liveness_mmx\n"
    ".type liveness_mmx, @function\n"
    "liveness_mmx:\n"
    "  movd %eax, %mm3\n"
    "  movd %mm3, %eax\n"
    "  emms\n"
    "  ret\n"
    ".size liveness_mmx, .-liveness_mmx\n");

int main(void) { return 0; }
