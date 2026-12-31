/*
 * An index taken from a call's return register, which held a constant before the call
 * (#2699).  The slice takes rdx = 0x13 from before the call, so the bound is the exact
 * value 16, past the end of the table, and the read finds no entry.
 *
 * Expected CFG: f's jump has its 4 cases.
 */
        .text
        .hidden f, g
        .globl  f
        .type   f, @function
f:
        push    %rbx
        mov     $0x13, %edx
        call    g
        add     $-3, %rdx
        lea     T(%rip), %rcx
        movslq  (%rcx,%rdx,4), %rdx
        add     %rcx, %rdx
        jmp     *%rdx
.Lc0:   mov     $10, %eax
        pop     %rbx
        ret
.Lc1:   mov     $11, %eax
        pop     %rbx
        ret
.Lc2:   mov     $12, %eax
        pop     %rbx
        ret
.Lc3:   mov     $13, %eax
        pop     %rbx
        ret
        .size   f, .-f

        .globl  g
        .type   g, @function
g:
        mov     %rdi, %rax
        mov     %rsi, %rdx
        ret
        .size   g, .-g

        .section .rodata
        .p2align 2
T:      .long   .Lc0-T, .Lc1-T, .Lc2-T, .Lc3-T
        .long   0x7fffffff, 0x7fffffff
