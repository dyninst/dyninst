/*
 * An index taken from a system call's return register (rax), which held the call number
 * before the call.  The slice takes rax = 39 from before the syscall, so the bound is the
 * exact value 3 and the read finds one entry.
 *
 * Expected CFG: f's jump has its 4 cases.
 */
        .text
        .hidden f
        .globl  f
        .type   f, @function
f:
        push    %rbx
        mov     $39, %eax
        syscall
        add     $-36, %rax
        lea     T(%rip), %rdx
        movslq  (%rdx,%rax,4), %rcx
        add     %rdx, %rcx
        jmp     *%rcx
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

        .section .rodata
        .p2align 2
T:      .long   .Lc0-T, .Lc1-T, .Lc2-T, .Lc3-T
        .long   0x7fffffff, 0x7fffffff
