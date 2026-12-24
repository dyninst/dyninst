/*
 * tail_caller jumps to a function that has no symbol and that direct_caller
 * calls.  The parser does not take the jump for a tail call: the target is not
 * a symbol, and the instruction before the jump does not tear down a frame.
 * Finalizing tail_caller first walks through the jump into the callee, finds
 * that the callee has a call into it and marks the jump a tail call.  caller
 * is the only caller of tail_caller.
 *
 * Expected CFG: tail_caller holds only its entry block.  The callee's return
 * has a return edge to the fall-through of direct_caller's call and none to
 * the fall-through of caller's call.
 */
        .text
        .hidden caller, tail_caller, direct_caller

        .globl  caller
        .type   caller, @function
caller:
        call    tail_caller
        ret
        .size   caller, .-caller

        .globl  tail_caller
        .type   tail_caller, @function
tail_caller:
        mov     $1, %eax
        jmp     .Lcallee
        .size   tail_caller, .-tail_caller

        .globl  direct_caller
        .type   direct_caller, @function
direct_caller:
        call    .Lcallee
        ret
        .size   direct_caller, .-direct_caller

.Lcallee:
        add     %edi, %eax
        ret

        .section .note.GNU-stack,"",@progbits
