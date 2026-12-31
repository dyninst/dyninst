/*
 * An index read from a stack slot that is 0 at entry and that a callee writes through
 * its address (#2700).  The slice takes the slot as 0 across the call, so the bound is
 * the exact value -1 and the read finds no entry.
 *
 * Expected CFG: f's jump has its 4 cases.
 */
        .text
        .hidden f, set
        .globl  f
        .type   f, @function
f:
        push    %rbp
        mov     %rsp, %rbp
        sub     $16, %rsp
        movl    $0, -4(%rbp)
        lea     -4(%rbp), %rdi
        call    set
        mov     -4(%rbp), %edx
        dec     %edx
        lea     T(%rip), %rsi
        movslq  (%rsi,%rdx,4), %rdx
        add     %rsi, %rdx
        jmp     *%rdx
.Lc0:   mov     $10, %eax
        leave
        ret
.Lc1:   mov     $11, %eax
        leave
        ret
.Lc2:   mov     $12, %eax
        leave
        ret
.Lc3:   mov     $13, %eax
        leave
        ret
        .size   f, .-f

        .globl  set
        .type   set, @function
set:
        movl    %esi, (%rdi)
        ret
        .size   set, .-set

        .section .rodata
        .p2align 2
T:      .long   .Lc0-T, .Lc1-T, .Lc2-T, .Lc3-T
        .long   0x7fffffff, 0x7fffffff
