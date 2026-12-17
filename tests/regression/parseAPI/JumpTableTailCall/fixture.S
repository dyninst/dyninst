.text
.globl callee, table_tail
.hidden callee, table_tail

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

.section .rodata
.balign 4
.Ltable:
    .long .Lcase0 - .Ltable
    .long callee - .Ltable

.section .note.GNU-stack, "", @progbits
