// A block that one function is still parsing must not be taken over by the
// merge of two overlapping blocks of another function (issue 1674).
// x86-64, parsed, never run.
//
//   f1   jumps over a lock prefix, so its code is decoded from .Llock and
//        from .Lnolock; the two decodings meet again at .Lcommon
//   g    jumps to .Lcommon: its block runs from .Lcommon to the jne
//   h    jumps to .Lmid: its block runs from .Lmid to the jne
//
// pulled_block_offsets gives the test the offsets of the labels from f1. It
// is an object, so it does not add a function for the parser. out is local,
// so that the assembler can encode the jne to it in two bytes.
	.text
	.globl	f1
	.type	f1, @function
f1:
	test	%edx, %edx
	je	.Lnolock
.Llock:
	.byte	0xf0
.Lnolock:
	cmpxchg	%rsi, (%rdi)
.Lcommon:
	mov	%rax, %rcx
	add	$1, %rcx
.Lmid:
	sub	$2, %rcx
	test	%rcx, %rcx
.Ljne:
	jne	out
.Lret:
	ret
.Lf1_end:
	.size	f1, .-f1

	.globl	g
	.type	g, @function
g:
	mov	%rdi, %rax
	jmp	.Lcommon
	.size	g, .-g

	.globl	h
	.type	h, @function
h:
	mov	%rsi, %rcx
	jmp	.Lmid
	.size	h, .-h

	.type	out, @function
out:
	ret
	.size	out, .-out

// In the order of enum Label in block_pull_race.cpp
	.section	.rodata
	.globl	pulled_block_offsets
	.type	pulled_block_offsets, @object
	.p2align	3
pulled_block_offsets:
	.quad	.Llock - f1
	.quad	.Lnolock - f1
	.quad	.Lcommon - f1
	.quad	.Lmid - f1
	.quad	.Ljne - f1
	.quad	.Lret - f1
	.quad	.Lf1_end - f1
	.size	pulled_block_offsets, .-pulled_block_offsets

	.section	.note.GNU-stack,"",@progbits
