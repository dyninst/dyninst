/*
 * Never executed: CFI for the test of .eh_frame FDEs that start a part split
 * off from a function. Built for x86_64 and, with -m32, for i386.
 *
 * cold_part is what GCC 8 emits for a part of a function that only an
 * exception handler enters (foo.cold): a one-byte nop, after which the CFI
 * describes the frame that the function had already built. Its CFA offset is
 * one stack slot more than a single byte at a function's entry can reach.
 *
 * pushes_first is a function whose first instruction, one byte long, pushes
 * a register: the largest CFA offset a function can have after its first byte.
 */
#if defined(__x86_64__)
#define STACK_SLOT 8
#define SAVED_REG %rbx
#else
#define STACK_SLOT 4
#define SAVED_REG %ebx
#endif

.text
.globl pushes_first, cold_part
.hidden pushes_first, cold_part
.type pushes_first, %function
pushes_first:
    .cfi_startproc
    push SAVED_REG
    .cfi_def_cfa_offset 2 * STACK_SLOT /* The return address and the push. */
    .cfi_offset SAVED_REG, -2 * STACK_SLOT
    pop SAVED_REG
    .cfi_restore SAVED_REG
    .cfi_def_cfa_offset STACK_SLOT
    ret
    .cfi_endproc
.size pushes_first, .-pushes_first

.type cold_part, %function
cold_part:
    .cfi_startproc
    nop
    .cfi_def_cfa_offset 3 * STACK_SLOT
    .cfi_offset SAVED_REG, -2 * STACK_SLOT
    ud2
    .cfi_endproc
.size cold_part, .-cold_part

.section .note.GNU-stack,"",%progbits
