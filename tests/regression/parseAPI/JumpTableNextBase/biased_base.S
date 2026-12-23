/*
 * A table base loaded with an offset (counterexample for a cut at every lea target).
 *
 * f1 switches over 0..7 with a range check, so its read has a real bound of 8 entries
 * from T1.  f2 switches over 2..5 and, instead of subtracting 2 from the index, folds it
 * into the base: lea T2-8(%rip).  T2 directly follows T1, so T2-8 is T1's 7th entry.  A
 * cut at the next lea target above T1 would end f1's table after 6 entries, although its
 * read is bounded.
 *
 * Expected CFG: f1's jump has its 8 cases, f2's jump its 4.
 */
        .text
        .hidden f1, f2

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

        .globl  f2
        .type   f2, @function
        .p2align 4
f2:
        and     $3, %edi
        add     $2, %edi                /* the index is 2..5 */
        mov     %edi, %eax
        lea     T2-8(%rip), %rcx        /* biased base: T2 - 2 * 4 */
        movslq  (%rcx,%rax,4), %rax
        add     %rcx, %rax
        jmp     *%rax
.Lf2_c2: mov    $22, %eax
        ret
.Lf2_c3: mov    $23, %eax
        ret
.Lf2_c4: mov    $24, %eax
        ret
.Lf2_c5: mov    $25, %eax
        ret
        .size   f2, .-f2

        .section .rodata
        .p2align 2
T1:     .long   .Lf1_c0 - T1, .Lf1_c1 - T1, .Lf1_c2 - T1, .Lf1_c3 - T1
        .long   .Lf1_c4 - T1, .Lf1_c5 - T1, .Lf1_c6 - T1, .Lf1_c7 - T1
T2:     .long   .Lf2_c2 - (T2 - 8), .Lf2_c3 - (T2 - 8), .Lf2_c4 - (T2 - 8), .Lf2_c5 - (T2 - 8)
        .long   0x7fffffff, 0x7fffffff  /* not code: every read stops here */

        .section .note.GNU-stack,"",@progbits
