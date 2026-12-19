/*
 * An index kept in a callee-saved register (rbx) across a call, and bounded before the
 * call.  The callee must preserve rbx, so the bound [0,3] from the compare still holds at
 * the jump.  The table is followed by two more entries that point into f: a read that
 * lost the bound would take them as cases.
 *
 * Expected CFG: f's jump has its 4 cases.
 */
        .text
        .hidden f, g
        .globl  f
        .type   f, @function
f:
        push    %rbx
        mov     %edi, %ebx
        cmp     $3, %ebx
        ja      .Ldefault
        call    g
        lea     T(%rip), %rcx
        movslq  (%rcx,%rbx,4), %rdx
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
.Ldefault:
        xor     %eax, %eax
.Lnot_a_case:
        pop     %rbx
        ret
        .size   f, .-f

        .globl  g
        .type   g, @function
g:
        mov     $0x13, %edx
        mov     %rdi, %rax
        ret
        .size   g, .-g

        .section .rodata
        .p2align 2
T:      .long   .Lc0-T, .Lc1-T, .Lc2-T, .Lc3-T
        .long   .Ldefault-T, .Lnot_a_case-T
        .long   0x7fffffff, 0x7fffffff
