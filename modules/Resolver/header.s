@ Resolver: host name lookups for RISC OS on Linux, answered by Linux
@ (the images' rol-resolvd, through Linux's own resolver: /etc/hosts, DNS
@ and whatever else /etc/nsswitch.conf names). It takes the place of the
@ ROM's Resolver, with the same title, SWI chunk and command. See
@ resolver.c.
@
@ Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).

	.syntax	unified
	.arm
	.section .text.header, "ax"
	.global	module_start
module_start:
	.word	0				@ start
	.word	cm_init - module_start
	.word	cm_final - module_start
	.word	0				@ service call handler
	.word	title - module_start
	.word	help - module_start
	.word	commands - module_start
	.word	0x46000				@ the Resolver's SWI chunk
	.word	cm_swi - module_start
	.word	swi_names - module_start
	.word	0				@ SWI decoding code
	.word	0				@ messages file
	.word	flags - module_start

title:	.asciz	"Resolver"
help:	.asciz	"Resolver\t1.00 (28 Dec 2026) Host names looked up by Linux"
swi_names:
	.asciz	"Resolver\0GetHostByName\0GetHost\0GetCache\0CacheControl\0"
	.align	2
commands:
	.asciz	"ResolverConfig"
	.align	2
	.word	cm_command_0 - module_start
	.word	0				@ no parameters
	.word	0
	.word	cfg_help - module_start
	.word	0
cfg_help:
	.asciz	"*ResolverConfig forgets the names the Resolver has looked up, so that they are looked up again. Linux does the lookups, with its own settings (/etc/resolv.conf, /etc/hosts): the Inet$ variables are not used.\rSyntax: *ResolverConfig"
	.align	2
flags:	.word	1				@ 32-bit compatible

@ int escape_state(void): 1 if Escape has been pressed (not acknowledged)
	.global	escape_state
escape_state:
	stmfd	sp!, {lr}
	swi	0x2002C				@ XOS_ReadEscapeState
	movcc	r0, #0
	movcs	r0, #1
	ldmfd	sp!, {pc}

	.include "cmodule.inc"
	CM_COMMAND 0
