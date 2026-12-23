/*
 * An -O0 switch: the index lives in a stack slot whose address the function never takes.
 * A call lies between the store and the range check and none between the check and the
 * load, so the check's bound [0,7] holds at the load.  The two entries after the table
 * lead to code in f that only a read past the 8 cases reaches.
 *
 * Expected CFG: f's jump has its 8 cases.
 */
        .text
        .hidden f, g
        .globl  f
        .type   f, @function
f:
        push    %rbp
        mov     %rsp, %rbp
        sub     $16, %rsp
        mov     %edi, -4(%rbp)
        call    g
        cmpl    $7, -4(%rbp)
        ja      .Ldef
        mov     -4(%rbp), %eax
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
        jmp     .Lout
.Ldef:  mov     $0, %eax
.Lout:  leave
        ret
# Reached only by reading past the table's 8 entries.
.Lp0:   mov     $20, %eax
        leave
        ret
.Lp1:   mov     $21, %eax
        leave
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
        .long   .Lp0-T, .Lp1-T
        .long   0x7fffffff, 0x7fffffff
