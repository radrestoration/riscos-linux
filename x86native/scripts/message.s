@ Message: a RISC OS Utility (filetype &FFC) that shows its command tail in a desktop message box with an OK button,
@ so an Obey file run from the Filer can say what it did without opening a command window:
@     Run <Obey$Dir>.Message x86-64 programs now run inside RISC OS
@ Outside the desktop (or if the Wimp refuses) it prints the text instead.
@ A Utility runs in the RMA without replacing the current application. Position independent: no relocations.
@
@ MIT licence (see LICENSE).

	.equ	X, 0x20000
	.equ	OS_Write0, 0x02
	.equ	OS_NewLine, 0x03
	.equ	Wimp_ReportError, 0x400DF

	.text
	.arm
	stmfd	sp!, {r4-r6, lr}
	sub	sp, sp, #260		@ the error block: a number, then the text
	mov	r0, #0
	str	r0, [sp]
	add	r2, sp, #4
	mov	r3, #250		@ room for the text
skip:	ldrb	r0, [r1]		@ R1: the command tail; leading spaces skipped
	cmp	r0, #' '
	addeq	r1, r1, #1
	beq	skip
copy:	ldrb	r0, [r1], #1
	cmp	r0, #' '		@ a control character ends it
	blo	end
	strb	r0, [r2], #1
	subs	r3, r3, #1
	bne	copy
end:	mov	r0, #0
	strb	r0, [r2]
	mov	r0, sp
	mov	r1, #0x11		@ an OK button, the title as it is (no "Error from")
	adr	r2, title
	swi	X | Wimp_ReportError
	bvc	done
	add	r0, sp, #4		@ no desktop: print it
	swi	X | OS_Write0
	swi	X | OS_NewLine
done:	mov	r0, #0
	msr	APSR_nzcvq, r0		@ V clear: no error
	add	sp, sp, #260
	ldmfd	sp!, {r4-r6, pc}
title:	.asciz	"Demo64-x86"
	.align	2
