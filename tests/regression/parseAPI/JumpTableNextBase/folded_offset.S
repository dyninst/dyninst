/*
 * A jump table read through a displacement that holds the index offset, so that the read
 * starts below the table base the code loads.
 *
 * f2 switches over 1..6 without a range check, so its read has no bound.  The compiler folds
 * the -1 into the memory operand: lea T2(%rip) and movslq -4(%rcx,%rax,4), so the read for
 * index 0 is the word before T2.  The next table base above that first read is T2 itself,
 * and a read cut there would end before T2's first entry.  The cut must take the next base
 * above the table the code loads, T2.
 *
 * Whatever precedes a table is read too, as an entry relative to T2.  Here the word before T2
 * decodes to f2's first case, so that it adds no target of its own; the test is about where
 * the read ends, not where it starts.
 *
 * Expected CFG: f1's jump has its 4 cases, f2's jump its 6.
 */
        .text
        .hidden f1, f2

        .globl  f1
        .type   f1, @function
        .p2align 4
f1:
        cmp     $3, %edi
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
.Lf1_def:
        xor     %eax, %eax
        ret
        .size   f1, .-f1

        .globl  f2
        .type   f2, @function
        .p2align 4
f2:
        mov     %edi, %eax              /* the index is 1..6, unchecked */
        lea     T2(%rip), %rcx
        movslq  -4(%rcx,%rax,4), %rax   /* T2[index - 1] */
        add     %rcx, %rax
        jmp     *%rax
.Lf2_c1: mov    $21, %eax
        ret
.Lf2_c2: mov    $22, %eax
        ret
.Lf2_c3: mov    $23, %eax
        ret
.Lf2_c4: mov    $24, %eax
        ret
.Lf2_c5: mov    $25, %eax
        ret
.Lf2_c6: mov    $26, %eax
        ret
        .size   f2, .-f2

        .section .rodata
        .p2align 2
T1:     .long   .Lf1_c0 - T1, .Lf1_c1 - T1, .Lf1_c2 - T1, .Lf1_c3 - T1
        .long   .Lf2_c1 - T2            /* the word before T2: decodes to f2's first case */
T2:     .long   .Lf2_c1 - T2, .Lf2_c2 - T2, .Lf2_c3 - T2, .Lf2_c4 - T2, .Lf2_c5 - T2, .Lf2_c6 - T2
        .long   0x7fffffff, 0x7fffffff  /* not code: every read stops here */

        .section .note.GNU-stack,"",@progbits
