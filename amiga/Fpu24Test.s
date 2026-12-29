| Fpu24Test - does the FPU drop the high byte of an address, as the CPU does
| with 24-bit addressing (68020 with cpu_24bit_addressing=true)?
|
| Usage: Fpu24Test (from the Shell)
| Needs an FPU and 24-bit addressing; without it the program only says so.
| Each of 1000 passes stores and loads a number through a pointer with $01 in
| the high byte, and checks it through the plain pointer. All five counts
| want 0. The FPU JIT did not mask the address of double and extended
| accesses (FMOVE.D, FMOVE.X, FMOVEM.X), only the integer ones.
|
| A test, not a tool for the users: built by build.sh into tests/.

	.text
	.globl	_start

_start:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	movea.l	4,%a6
	lea	dosname(%pc),%a1
	moveq	#36,%d0
	jsr	-552(%a6)		| OpenLibrary
	tst.l	%d0
	beq	exit
	movea.l	%d0,%a4
	movea.l	%a4,%a6
	jsr	-60(%a6)		| Output
	lea	outfh(%pc),%a0
	move.l	%d0,(%a0)

	movea.l	4,%a6
	move.w	296(%a6),%d0		| AttnFlags: 68881, 68882, FPU40
	andi.w	#0x70,%d0
	bne.s	1f
	lea	nofpu(%pc),%a0
	bsr	print
	bra	done
1:
	lea	buf(%pc),%a2
	move.l	%a2,%d0
	andi.l	#0x00ffffff,%d0
	ori.l	#0x01000000,%d0
	movea.l	%d0,%a3			| the same address with 24 bits
	move.l	#0x12345678,(%a2)	| twice: no chance match
	move.l	(%a3),%d0
	cmpi.l	#0x12345678,%d0
	bne.s	2f
	move.l	#0x9abcdef0,(%a2)
	move.l	(%a3),%d0
	cmpi.l	#0x9abcdef0,%d0
	beq.s	1f
2:	lea	no24(%pc),%a0
	bsr	print
	bra	done
1:
	lea	cnt(%pc),%a5
	move.w	#1000,%d7
loop:
	moveq	#0,%d6
	move.w	%d7,%d6
	fmove.l	%d6,%fp0
	lea	buf2(%pc),%a0		| what has to be there

	bsr	clear			| FMOVE.D store
	fmove.d	%fp0,(%a0)
	fmove.d	%fp0,(%a3)
	bsr	compare
	add.l	%d0,(%a5)

	fmove.l	#0,%fp1			| FMOVE.D load
	fmove.d	%fp0,(%a2)
	fmove.d	(%a3),%fp1
	bsr	checkfp1
	add.l	%d0,4(%a5)

	bsr	clear			| FMOVE.X store
	fmove.x	%fp0,(%a0)
	fmove.x	%fp0,(%a3)
	bsr	compare
	add.l	%d0,8(%a5)

	fmove.l	#0,%fp1			| FMOVE.X load
	fmove.x	%fp0,(%a2)
	fmove.x	(%a3),%fp1
	bsr	checkfp1
	add.l	%d0,12(%a5)

	bsr	clear			| FMOVEM.X store and load
	fmovem.x %fp0,(%a0)
	fmovem.x %fp0,(%a3)
	bsr	compare
	move.l	%d0,%d5
	fmove.l	#0,%fp1
	fmovem.x (%a3),%fp1
	bsr	checkfp1
	or.l	%d5,%d0
	add.l	%d0,16(%a5)

	subq.w	#1,%d7
	bne	loop

	lea	l_ds(%pc),%a0
	move.l	(%a5)+,%d0
	bsr	result
	lea	l_dl(%pc),%a0
	move.l	(%a5)+,%d0
	bsr	result
	lea	l_xs(%pc),%a0
	move.l	(%a5)+,%d0
	bsr	result
	lea	l_xl(%pc),%a0
	move.l	(%a5)+,%d0
	bsr	result
	lea	l_mm(%pc),%a0
	move.l	(%a5)+,%d0
	bsr	result

done:
	movea.l	4,%a6
	movea.l	%a4,%a1
	jsr	-414(%a6)		| CloseLibrary
exit:
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	moveq	#0,%d0
	rts

| both buffers to 0
clear:
	clr.l	(%a2)
	clr.l	4(%a2)
	clr.l	8(%a2)
	clr.l	(%a0)
	clr.l	4(%a0)
	clr.l	8(%a0)
	rts

| d0 = 1 if the buffers differ
compare:
	moveq	#1,%d0
	move.l	(%a2),%d1
	cmp.l	(%a0),%d1
	bne.s	1f
	move.l	4(%a2),%d1
	cmp.l	4(%a0),%d1
	bne.s	1f
	move.l	8(%a2),%d1
	cmp.l	8(%a0),%d1
	bne.s	1f
	moveq	#0,%d0
1:	rts

| d0 = 1 if fp1 is not d6
checkfp1:
	moveq	#0,%d0
	fmove.l	%fp1,%d1
	cmp.l	%d6,%d1
	beq.s	1f
	moveq	#1,%d0
1:	rts

| the label at a0, then d0
result:
	bsr	print
	bsr	printhex
	lea	nl(%pc),%a0
	bra	print

| print the 0-terminated string at a0
print:
	movem.l	%d0-%d3/%a0-%a1/%a6,-(%sp)
	move.l	%a0,%d2
	moveq	#-1,%d3
1:	addq.l	#1,%d3
	tst.b	(%a0)+
	bne.s	1b
	move.l	outfh(%pc),%d1
	movea.l	%a4,%a6
	jsr	-48(%a6)		| Write
	movem.l	(%sp)+,%d0-%d3/%a0-%a1/%a6
	rts

| print d0 as 8 hex digits
printhex:
	movem.l	%d0-%d2/%a0,-(%sp)
	lea	hexbuf(%pc),%a0
	moveq	#7,%d2
1:	rol.l	#4,%d0
	move.b	%d0,%d1
	andi.b	#15,%d1
	addi.b	#'0',%d1
	cmpi.b	#'9',%d1
	bls.s	2f
	addq.b	#7,%d1
2:	move.b	%d1,(%a0)+
	dbra	%d2,1b
	lea	hexbuf(%pc),%a0
	bsr	print
	movem.l	(%sp)+,%d0-%d2/%a0
	rts

	.even
outfh:	.long	0
hexbuf:	.ascii	"00000000"
	.byte	0
dosname: .asciz	"dos.library"
nofpu:	.asciz	"No FPU\n"
nl:	.byte	10,0
no24:	.asciz	"No 24-bit addressing here, nothing tested\n"
l_ds:	.asciz	"FMOVE.D store errors  (want 00000000): "
l_dl:	.asciz	"FMOVE.D load errors   (want 00000000): "
l_xs:	.asciz	"FMOVE.X store errors  (want 00000000): "
l_xl:	.asciz	"FMOVE.X load errors   (want 00000000): "
l_mm:	.asciz	"FMOVEM.X errors       (want 00000000): "
	.balign	4
cnt:	.long	0,0,0,0,0
buf:	.long	0,0,0
buf2:	.long	0,0,0
