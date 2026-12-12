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
    ".size liveness_sc, .-liveness_sc\n"

    // A trap's handler gets every register, even r11, which nothing here
    // reads or writes and no call or return reads (it is volatile).
    ".globl liveness_trap\n"
    ".type liveness_trap, @function\n"
    "liveness_trap:\n"
    "  trap\n"
    "  blr\n"
    ".size liveness_trap, .-liveness_trap\n"

    // So does a conditional trap's (twi: when r3 is 0), which may be taken.
    ".globl liveness_twi\n"
    ".type liveness_twi, @function\n"
    "liveness_twi:\n"
    "  tweqi 3, 0\n"
    "  blr\n"
    ".size liveness_twi, .-liveness_twi\n");

int main(void) { return 0; }
