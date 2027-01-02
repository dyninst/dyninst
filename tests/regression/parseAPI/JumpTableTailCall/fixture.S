.text
.globl callee, table_tail, target_fn, vd
.hidden callee, table_tail, target_fn, vd

.type callee, @function
callee:
    mov %rdi, %rax
    ret
.size callee, .-callee

/* A jump table with one slot inside the function and one at the entry of callee. */
.type table_tail, @function
table_tail:
    cmp $1, %rsi
    ja .Ldefault
    lea .Ltable(%rip), %rax
    movslq (%rax,%rsi,4), %rcx
    add %rax, %rcx
    jmp *%rcx
.Lcase0:
    xor %eax, %eax
    ret
.Ldefault:
    mov $1, %eax
    ret
.size table_tail, .-table_tail

.type target_fn, @function
target_fn:
    mov $7, %eax
    ret
.size target_fn, .-target_fn

/* A table whose slot into target_fn is found only when the table is read again: the first
 * read sees k = 0 (bound {0}); once .Lk0, which sets k = 2, is parsed, the value-driven
 * re-read sees {0, 2} and adds slot 2, the entry of target_fn. Slot 1 is never used. */
.type vd, @function
vd:
    xor %eax, %eax
.Lloop:
    mov %eax, %eax
    lea .Ltv(%rip), %rcx
    movslq (%rcx,%rax,4), %rax
    add %rcx, %rax
    jmp *%rax
.Lk0:
    mov $2, %eax
    jmp .Lloop
.Lk1:
    mov $1, %eax
    ret
.size vd, .-vd

.section .rodata
.balign 4
.Ltable:
    .long .Lcase0 - .Ltable
    .long callee - .Ltable
.balign 4
.Ltv:
    .long .Lk0 - .Ltv
    .long .Lk1 - .Ltv
    .long target_fn - .Ltv
    .long 0x7fff0000    /* not an entry: ends any scan */

.section .note.GNU-stack, "", @progbits
