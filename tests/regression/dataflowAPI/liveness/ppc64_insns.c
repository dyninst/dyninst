/*
 * ppc64 functions for liveness_ppc64. They are written in assembly so the
 * instructions are exactly the ones the test checks, and they are never
 * called: the test only parses this program.
 */

__asm__(
    ".text\n"

    // sc takes the system call number in r0 and its arguments in r3-r8.
    ".globl liveness_sc\n"
    ".type liveness_sc, @function\n"
    "liveness_sc:\n"
    "  li 0, 4\n"
    "  li 3, 1\n"
    "  sc\n"
    "  blr\n"
    ".size liveness_sc, .-liveness_sc\n");

int main(void) { return 0; }
