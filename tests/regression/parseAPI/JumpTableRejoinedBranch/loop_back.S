/*
 * y = 0;  while (x > 7) ;  switch (x + y)
 * The taken outcome of the range check loops back to the check through .Lw, a block that
 * holds no instruction of the index slice.  Only the not-taken outcome reaches the jump, so
 * the check's bound [0,7] holds there.  y is set before the loop, so the index slice goes
 * through the loop's edges.  The two entries after the table lead to code in f that only a
 * read past the 8 cases reaches.
 *
 * Expected CFG: f's jump has its 8 cases.
 */
        .text
        .hidden f
        .globl  f
        .type   f, @function
f:
        push    %rbx
        mov     %edi, %ebx
        mov     $0, %ecx
        jmp     .Lchk
.Lw:    nop
        jmp     .Lchk
.Lchk:  cmp     $7, %ebx
        ja      .Lw
        mov     %ebx, %eax
        add     %ecx, %eax
        lea     T(%rip), %rdx
        movslq  (%rdx,%rax,4), %rax
        add     %rdx, %rax
        jmp     *%rax
.Lc0:   mov     $10, %eax
        jmp     .Lout
.Lc1:   mov     $11, %eax
        jmp     .Lout
.Lc2:   mov     $12, %eax
        jmp     .Lout
.Lc3:   mov     $13, %eax
        jmp     .Lout
.Lc4:   mov     $14, %eax
        jmp     .Lout
.Lc5:   mov     $15, %eax
        jmp     .Lout
.Lc6:   mov     $16, %eax
        jmp     .Lout
.Lc7:   mov     $17, %eax
.Lout:  pop     %rbx
        ret
# Reached only by reading past the table's 8 entries.
.Lp0:   mov     $20, %eax
        pop     %rbx
        ret
.Lp1:   mov     $21, %eax
        pop     %rbx
        ret
        .size   f, .-f

        .section .rodata
        .p2align 2
T:      .long   .Lc0-T, .Lc1-T, .Lc2-T, .Lc3-T, .Lc4-T, .Lc5-T, .Lc6-T, .Lc7-T
        .long   .Lp0-T, .Lp1-T
        .long   0x7fffffff, 0x7fffffff
