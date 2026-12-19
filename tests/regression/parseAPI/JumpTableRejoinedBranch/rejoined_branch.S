/*
 * x &= 7;  flag = (x <= 3);  g(flag);  switch (x)
 * Both outcomes of the `ja` reach the jump.  They rejoin at .Lm, a block that holds no
 * instruction of the index slice and ends in a call, so the next slice instruction is in
 * a later block.  The index is [0,7] on both outcomes together.
 *
 * Expected CFG: f's jump has its 8 cases.
 */
        .text
        .hidden f, g
        .globl  f
        .type   f, @function
f:
        push    %rbx
        mov     %edi, %ebx
        and     $7, %ebx
        xor     %esi, %esi
        cmp     $3, %ebx
        ja      .Lm
        mov     $1, %esi
.Lm:    mov     %esi, %edi
        call    g
        mov     %ebx, %eax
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
        .size   f, .-f

        .globl  g
        .type   g, @function
g:
        ret
        .size   g, .-g

        .section .rodata
        .p2align 2
T:      .long   .Lc0-T, .Lc1-T, .Lc2-T, .Lc3-T, .Lc4-T, .Lc5-T, .Lc6-T, .Lc7-T
        .long   0x7fffffff, 0x7fffffff
