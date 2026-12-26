@ Message: a RISC OS Utility (filetype &FFC) that shows its command tail in a desktop message box with an OK button,
@ so an Obey file run from the Filer can say what it did without opening a command window:
@     Run <Obey$Dir>.Message x86-64 programs now run inside RISC OS (heap <X86Run$Linux> MB)
@ The text goes through OS_GSTrans first, so system variables in it are replaced (a program's arguments aren't).
@ Outside the desktop the Wimp prints it and waits for a key.
@ A Utility runs in the RMA without replacing the current application. Position independent: no relocations.
@
@ MIT licence (see LICENSE).

	.equ	X, 0x20000
	.equ	OS_GSTrans, 0x27
	.equ	Wimp_ReportError, 0x400DF

	.text
	.arm
	stmfd	sp!, {r4-r6, lr}
	sub	sp, sp, #260		@ the error block: a number, then the text
	mov	r0, #0
	str	r0, [sp]
skip:	ldrb	r0, [r1]		@ R1: the command tail; leading spaces skipped
	cmp	r0, #' '
	addeq	r1, r1, #1
	beq	skip
	mov	r0, r1			@ GSTrans it into the block: variables replaced, quotes and spaces kept
	add	r1, sp, #4
	mov	r2, #250
	orr	r2, r2, #1 << 30
	swi	X | OS_GSTrans
	movvs	r2, #0
	cmp	r2, #250
	movhi	r2, #250
	add	r1, sp, #4
	mov	r0, #0
	strb	r0, [r1, r2]		@ terminated
	mov	r0, sp
	ldr	r1, flags		@ new style, an information box, OK, the title as it is
	adr	r2, title
	adr	r3, sprite
	mov	r4, #1			@ (the Wimp's sprites)
	mov	r5, #0
	swi	X | Wimp_ReportError
	mov	r0, #0
	msr	APSR_nzcvq, r0		@ V clear: no error
	add	sp, sp, #260
	ldmfd	sp!, {r4-r6, pc}
flags:	.word	0x1 | 0x10 | 0x100 | (1 << 9)
title:	.asciz	"Demo64-x86"
sprite:	.asciz	""			@ (no sprite of its own: the information icon alone)
	.align	2
