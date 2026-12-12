/*
 * i386 functions for liveness_i386. They are written in assembly so the
 * instructions are exactly the ones the test checks, and they are never
 * called: the test only parses this program, which is linked without a C
 * library so that no 32-bit one is needed.
 */

__asm__(
    ".text\n"

    // int 0x80 is the system call interface: it reads its arguments in eax,
    // ebx, ecx, edx, esi, edi and ebp, and nothing else.
    ".globl liveness_int80\n"
    ".type liveness_int80, @function\n"
    "liveness_int80:\n"
    "  movd %eax, %xmm1\n"
    "  mov $5, %ecx\n"
    "  mov $4, %eax\n"
    "  int $0x80\n"
    "  ret\n"
    ".size liveness_int80, .-liveness_int80\n"

    // int3 traps to a debugger, which may read any register.
    ".globl liveness_int3\n"
    ".type liveness_int3, @function\n"
    "liveness_int3:\n"
    "  movd %eax, %xmm1\n"
    "  cmp %eax, %ecx\n"
    "  int3\n"
    "  ret\n"
    ".size liveness_int3, .-liveness_int3\n"

    // Any other vector is not a system call.
    ".globl liveness_int81\n"
    ".type liveness_int81, @function\n"
    "liveness_int81:\n"
    "  movd %eax, %xmm1\n"
    "  int $0x81\n"
    "  ret\n"
    ".size liveness_int81, .-liveness_int81\n"

    ".globl _start\n"
    ".type _start, @function\n"
    "_start:\n"
    "  hlt\n"
    ".size _start, .-_start\n");
