/*
 * aarch64 functions for liveness_aarch64. They are written in assembly so the
 * instructions are exactly the ones the test checks, and they are never
 * called: the test only parses this program.
 */

__asm__(
    ".text\n"

    // svc takes the system call number in x8 and its arguments in x0-x5.
    ".globl liveness_svc\n"
    ".type liveness_svc, %function\n"
    "liveness_svc:\n"
    "  mov x8, #64\n"
    "  mov x0, #1\n"
    "  svc #0\n"
    "  ret\n"
    ".size liveness_svc, .-liveness_svc\n");

int main(void) { return 0; }
