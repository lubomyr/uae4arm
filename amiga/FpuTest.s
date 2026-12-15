| FpuTest - checks infinities and NaNs through the FPU JIT
|
| Usage: FpuTest (from the Shell)
| Runs the tests in a loop so that the JIT compiles them, then prints the
| results of the last pass, each with what it should be. Run it on a 68020+
| with an FPU, with JIT and JIT FPU (compfpu) on, and without JIT for the
| interpreter: both have to come out right.
|
| What it covers: FMOVE.X of +inf and -inf to memory, FMOVE.X of +-inf, NaN
| and a number too big for a double from memory (seen as a double through
| FMOVE.D), and FCMP of +inf with itself. Before 1840c59 (the WinUAE FPU JIT
| fixes) all of them were wrong: infinities were stored as a NaN, and loaded
| as 1.0, a NaN as 1.5. The interpreter (fpp_native.cpp) had the same
| mistakes until the WinUAE fixes were ported there too: infinities stored
| as 2.0 and loaded as 0, a NaN loaded as an infinity, and FCMP of +inf with
| itself not equal.
|
| FST Dn and FSF Dn (Amiberry 7165b42b7): the FPU JIT emitted nothing for
| FST, the register kept its old byte (0 here) instead of $FF.
|
| FScc and FBcc keep the integer CCR (Amiberry 7165b42b7): the FPU JIT
| put the FPU condition codes into the CCR. Counts the passes where C of a
| CMP before them was wrong after them, want 0 0.
|
| A test, not a tool for the users: built by build.sh into tests/, not into
| amigaApps. Its results are kept in the code hunk, which the JIT does not
| mind as long as no compiled code is overwritten.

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
	movea.l	%d0,%a5
	movea.l	%a5,%a6
	jsr	-60(%a6)		| Output
	lea	outfh(%pc),%a0
	move.l	%d0,(%a0)

	fmove.l	%fpcr,%d0			| the FPCR we were given, shown first
	lea	r_fpcr+4(%pc),%a0
	move.l	%d0,(%a0)
	fmove.l	#0,%fpcr		| round to nearest, extended: the results
					| depend on the rounding mode
	lea	r_kccr(%pc),%a0
	clr.l	(%a0)+
	clr.l	(%a0)
	move.w	#499,%d7
loop:
	fmove.l	#1,%fp0
	fmove.l	#0,%fp1
	fdiv.x	%fp1,%fp0		| +inf
	lea	r_pinf(%pc),%a0
	fmove.x	%fp0,(%a0)
	fneg.x	%fp0,%fp2		| -inf
	lea	r_ninf(%pc),%a0
	fmove.x	%fp2,(%a0)

	lea	c_inf(%pc),%a0
	fmove.x	(%a0),%fp3
	lea	r_linf(%pc),%a0
	fmove.d	%fp3,(%a0)

	lea	c_ninf(%pc),%a0
	fmove.x	(%a0),%fp4
	lea	r_lninf(%pc),%a0
	fmove.d	%fp4,(%a0)

	lea	c_nan(%pc),%a0
	fmove.x	(%a0),%fp5
	lea	r_lnan(%pc),%a0
	fmove.d	%fp5,(%a0)

	lea	c_big(%pc),%a0
	fmove.x	(%a0),%fp6
	lea	r_lbig(%pc),%a0
	fmove.d	%fp6,(%a0)

	moveq	#0,%d6
	fcmp.x	%fp0,%fp0		| +inf against +inf
	fbne	1f
	moveq	#1,%d6
1:
	moveq	#0,%d4
	fst	%d4			| always true: $FF
	moveq	#-1,%d5
	fsf	%d5			| never: $00

| FScc and FBcc must keep the CCR: C of a CMP before them reaches SCS
	fmove.l	#1,%fp1
	ftst.x	%fp1
	cmp.w	#250,%d7		| C set for d7 < 250
	fseq	%d1
	scs	%d2
	cmp.w	#250,%d7
	scs	%d3
	cmp.b	%d2,%d3
	beq.s	1f
	lea	r_kccr(%pc),%a0
	addq.l	#1,(%a0)
1:	ftst.x	%fp1
	cmp.w	#250,%d7
	fbne	2f			| taken, ends the compiled block
	nop
2:	scs	%d2
	cmp.w	#250,%d7
	scs	%d3
	cmp.b	%d2,%d3
	beq.s	1f
	lea	r_kccr+4(%pc),%a0
	addq.l	#1,(%a0)
1:
	dbra	%d7,loop

	lea	r_fcmp+4(%pc),%a0
	move.l	%d6,(%a0)
	lea	r_fscc(%pc),%a0
	move.l	%d4,(%a0)+
	move.l	%d5,(%a0)
	move.l	r_fpcr+4(%pc),%d0
	fmove.l	%d0,%fpcr

| print the table: label, 3 or 2 longwords got, then what they should be
	lea	table(%pc),%a3
next:
	move.w	(%a3)+,%d4		| longwords, 0 = end
	beq	done
	move.w	(%a3)+,%d0		| offset of the label from table
	lea	table(%pc),%a0
	adda.w	%d0,%a0
	bsr	print
	move.w	(%a3)+,%d0		| offset of the result
	lea	table(%pc),%a2
	adda.w	%d0,%a2
	move.w	%d4,%d5
	subq.w	#1,%d5
1:	move.l	(%a2)+,%d0
	bsr	printhex
	dbra	%d5,1b
	lea	want(%pc),%a0
	bsr	print
	move.w	%d4,%d5
	subq.w	#1,%d5
1:	move.l	(%a3)+,%d0
	bsr	printhex
	dbra	%d5,1b
	lea	nl(%pc),%a0
	bsr	print
	bra	next

done:
	movea.l	4,%a6
	movea.l	%a5,%a1
	jsr	-414(%a6)		| CloseLibrary
exit:
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	moveq	#0,%d0
	rts

| print the 0-terminated string at a0
print:
	movem.l	%d0-%d3/%a0-%a1/%a6,-(%sp)
	move.l	%a0,%d2
	moveq	#-1,%d3
1:	addq.l	#1,%d3
	tst.b	(%a0)+
	bne.s	1b
	move.l	outfh(%pc),%d1
	movea.l	%a5,%a6
	jsr	-48(%a6)		| Write
	movem.l	(%sp)+,%d0-%d3/%a0-%a1/%a6
	rts

| print d0 as 8 hex digits and a space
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
hexbuf:	.ascii	"00000000 "
	.byte	0
	.even
c_inf:	.long	0x7fff0000,0,0
c_ninf:	.long	0xffff0000,0,0
c_nan:	.long	0x7fff0000,0x40000000,0
c_big:	.long	0x70000000,0x80000000,0

table:
	.word	2, l_fpcr-table, r_fpcr-table
	.long	0,0
	.word	3, l_pinf-table, r_pinf-table
	.long	0x7fff0000,0,0
	.word	3, l_ninf-table, r_ninf-table
	.long	0xffff0000,0,0
	.word	2, l_linf-table, r_linf-table
	.long	0x7ff00000,0
	.word	2, l_lninf-table, r_lninf-table
	.long	0xfff00000,0
	.word	2, l_lnan-table, r_lnan-table
	.long	0x7ff80000,0
	.word	2, l_lbig-table, r_lbig-table
	.long	0x7ff00000,0
	.word	2, l_fcmp-table, r_fcmp-table
	.long	0,1
	.word	2, l_fscc-table, r_fscc-table
	.long	0xff,0xffffff00
	.word	2, l_kccr-table, r_kccr-table
	.long	0,0
	.word	0

r_pinf:	.long	0,0,0
r_ninf:	.long	0,0,0
r_linf:	.long	0,0
r_lninf: .long	0,0
r_lnan:	.long	0,0
r_lbig:	.long	0,0
r_fcmp:	.long	0,0
r_fscc:	.long	0,0
r_kccr:	.long	0,0
r_fpcr:	.long	0,0

dosname: .asciz	"dos.library"
want:	.asciz	"  want "
nl:	.byte	10,0
l_pinf:	.asciz	"store +inf X:  "
l_ninf:	.asciz	"store -inf X:  "
l_linf:	.asciz	"load +inf X->D:         "
l_lninf: .asciz	"load -inf X->D:         "
l_lnan:	.asciz	"load NaN X->D:          "
l_lbig:	.asciz	"load 2^12289 X->D:      "
l_fcmp:	.asciz	"FCMP inf=inf (1=yes):   "
l_fscc:	.asciz	"FST Dn, FSF Dn:         "
l_kccr:	.asciz	"CCR lost FScc,FBcc:     "
l_fpcr:	.asciz	"FPCR at start (info):   "
	.even
