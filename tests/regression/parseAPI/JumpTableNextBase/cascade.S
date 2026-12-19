/*
 * Three jump tables back to back in .rodata: TL (fl's), T1 (fv's jump 1), T2 (fv's jump 2).
 * Each table's entries are relative to its own base.
 *
 * 1. fl never bounds its index, so its table is read past TL into T1.  T1[0], taken relative
 *    to TL, is fv's jump-1 lea, after jump 1's `and $3`; T1[1] relative to TL is junk, so the
 *    read stops there.
 * 2. fl's frame (largest hint gap, so it runs first) parses jump 1 without its bound and
 *    reads T1 into T2.  T2[0], relative to T1, is jump 2's movslq, after jump 2's `and $3`.
 * 3. Jump 2's base %r11 is set in fv's entry block, which fl's frame never parses, so
 *    jump 2 gets no table: it loses all 4 targets.
 * 4. T2 then is no known table start, so finalize_jump_tables cannot trim jump 1's
 *    over-read.
 *
 * The lea that loads each table's base ends every read at the next table, so none of this
 * happens.  fl's and jump 1's cases never return: a ret parsed in fl's frame would make fl
 * RETURN and end its run before it reaches jump 2.
 */
        .text
        .hidden fl, fv

        .globl  fl
        .type   fl, @function
        .p2align 4
fl:
        lea     TL(%rip), %rcx
        movslq  (%rcx,%rdi,4), %rax     /* %rdi is never bounded */
        add     %rcx, %rax
        jmp     *%rax
.Lfl_c0: mov    $10, %eax
        jmp     .Lfl_spin
.Lfl_c1: mov    $11, %eax
        jmp     .Lfl_spin
.Lfl_c2: mov    $12, %eax
        jmp     .Lfl_spin
.Lfl_c3: mov    $13, %eax
.Lfl_spin:                              /* fl never returns: a RETURN status would end its */
        pause                           /* frame's run before it reaches the over-read target */
        jmp     .Lfl_spin
        .skip   0x300                   /* largest hint gap: fl's frame runs first */
        .size   fl, .-fl

        .globl  fv
        .type   fv, @function
        .p2align 4
fv:
        push    %rbx
        lea     T2(%rip), %r11          /* jump 2's base, set once in the entry block */
        test    %edi, %edi
        jne     .Lj2
        movzbl  (%rsi), %eax
        and     $3, %eax                /* jump 1's bound */
.Lj1_lea:
        lea     T1(%rip), %rdx          /* 7 bytes */
        movslq  (%rdx,%rax,4), %rax     /* 4 bytes */
        add     %rdx, %rax              /* 3 bytes */
.Lj1_jmp:
        jmp     *%rax                   /* 2 bytes: .Lc1_0 = .Lj1_lea + 16 */
.Lc1_0: mov     $20, %eax               /* 5 */
        jmp     .Lc1_spin               /* 2 */
        .word   0                       /* .Lc1_0 + 7 = .Lc1_1 - 16: junk, ends fl's read */
        .fill   14, 1, 0x90
.Lc1_1: mov     $21, %eax
        jmp     .Lc1_spin
.Lc1_2: mov     $22, %eax
        jmp     .Lc1_spin
.Lc1_3: mov     $23, %eax
.Lc1_spin:                              /* jump 1's cases never return: fl's frame parses */
        pause                           /* them, and a ret would make fl RETURN and end */
        jmp     .Lc1_spin               /* its run before it reaches jump 2 */
        .p2align 4
.Lj2:
        movzbl  (%rsi), %eax            /* 3 bytes */
        and     $3, %eax                /* 3 bytes: jump 2's bound */
.Lj2_movs:
        movslq  (%r11,%rax,4), %rax     /* 4 bytes */
        add     %r11, %rax              /* 3 bytes */
.Lj2_jmp:
        jmp     *%rax                   /* 2 bytes */
        .fill   7, 1, 0x90              /* .Lc2_0 = .Lj2_movs + 16 */
.Lc2_0: mov     $30, %eax
        pop     %rbx
        ret
        .word   0                       /* .Lc2_0 + 7 = .Lc2_1 - 16: junk, ends jump 1's read */
        .fill   14, 1, 0x90
.Lc2_1: mov     $31, %eax
        pop     %rbx
        ret
.Lc2_2: mov     $32, %eax
        pop     %rbx
        ret
.Lc2_3: mov     $33, %eax
        pop     %rbx
        ret
        .size   fv, .-fv

        .section .rodata
        .p2align 2
TL:     .long   .Lfl_c0 - TL, .Lfl_c1 - TL, .Lfl_c2 - TL, .Lfl_c3 - TL
T1:     .long   .Lc1_0 - T1, .Lc1_1 - T1, .Lc1_2 - T1, .Lc1_3 - T1
T2:     .long   .Lc2_0 - T2, .Lc2_1 - T2, .Lc2_2 - T2, .Lc2_3 - T2
        .long   0x7fffffff, 0x7fffffff  /* not code: every read stops here */

        .section .note.GNU-stack,"",@progbits
