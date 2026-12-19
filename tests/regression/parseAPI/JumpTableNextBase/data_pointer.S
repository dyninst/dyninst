/*
 * A lea into the middle of a jump table that uses it as data (counterexample for a cut
 * at every lea target).
 *
 * f1 switches over 0..7 with a range check, so its read has a real bound of 8 entries
 * from T1.  g loads the address of T1's 5th entry and returns it.  A cut at the next lea
 * target above T1 would end f1's table after 4 entries, although its read is bounded.
 *
 * Expected CFG: f1's jump has its 8 cases.
 */
        .text
        .hidden f1, g

        .globl  f1
        .type   f1, @function
        .p2align 4
f1:
        cmp     $7, %edi
        ja      .Lf1_def
        mov     %edi, %eax
        lea     T1(%rip), %rcx
        movslq  (%rcx,%rax,4), %rax
        add     %rcx, %rax
        jmp     *%rax
.Lf1_c0: mov    $10, %eax
        ret
.Lf1_c1: mov    $11, %eax
        ret
.Lf1_c2: mov    $12, %eax
        ret
.Lf1_c3: mov    $13, %eax
        ret
.Lf1_c4: mov    $14, %eax
        ret
.Lf1_c5: mov    $15, %eax
        ret
.Lf1_c6: mov    $16, %eax
        ret
.Lf1_c7: mov    $17, %eax
        ret
.Lf1_def:
        xor     %eax, %eax
        ret
        .size   f1, .-f1

        .globl  g
        .type   g, @function
        .p2align 4
g:
        lea     T1+16(%rip), %rax       /* a pointer to T1[4], used as data */
        ret
        .size   g, .-g

        .section .rodata
        .p2align 2
T1:     .long   .Lf1_c0 - T1, .Lf1_c1 - T1, .Lf1_c2 - T1, .Lf1_c3 - T1
        .long   .Lf1_c4 - T1, .Lf1_c5 - T1, .Lf1_c6 - T1, .Lf1_c7 - T1
        .long   0x7fffffff, 0x7fffffff  /* not code: every read stops here */

        .section .note.GNU-stack,"",@progbits
