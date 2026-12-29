| CpuJitTest - checks NEGX, DIVL overflow and DIVL by zero through the JIT
|
| Usage: CpuJitTest (from the Shell)
| Runs the tests in a loop so that the JIT compiles them, then prints the
| results of the last pass, each with what it should be. Run it with JIT on
| and a 68020/030; with the interpreter all of them come out right anyway, so
| the same output with JIT off and on is what counts. On a 68040/060 some
| flags differ, the labels give those values in brackets.
|
| What it covers (Amiberry 0e94ef451, 2026-11-15, the ARM64 parts; ARM32 got
| the same fixes written for its code):
| - NEGX.B $80 and NEGX.W $8000: N and V were those of a 32-bit result, so
|   the CCR came out $11 instead of $1B;
| - DIVSL.L $80000000 / -1: no V, and the quotient and remainder registers
|   were overwritten instead of kept;
| - DIVUL.L and DIVSL.L by zero: the remainder register held garbage, the
|   flags were those of the previous instruction, and the exception frame
|   was built from stale state: wrong PC and instruction address, and a
|   register changed just before the DIV (d3) lost. On the 68040/060 the
|   flags these keep were read from the host flags, which no longer held the
|   CCR (Z came out set): each DIV starts from a CCR set for that, so kept
|   and cleared flags differ. The task's trap handler
|   (tc_TrapCode) records the stacked SR, PC and instruction address, and
|   counts the traps: 3 a pass, 1500 in all. Before the fix the results
|   still came out right, but the stale PC sent RTE back to an earlier
|   instruction, the DIVs ran again and again and the test took very long;
|   the count shows that.
|
| DIVS.W (Amiberry 9d3fc06bd, 2026-12): on the 68040/060 overflow and division
| by zero keep some flags too, but the compiled code read them from the host
| flags after its own compare. The instruction before also has to produce
| its flags, although DIVS seems to replace them all (the MOVEQ case).
|
| Amiberry 7165b42b7 (2026-11-06), these come out right before the fix only
| when the code goes through a memory handler, so they use the CIAs:
| - BTST and BCHG whose own Z nobody needs threw away the flags still
|   pending from the instruction before (C of a CMP here): a following
|   call (a CIA read by MOVEA, which keeps the flags) dropped them;
|   counts the passes where SCS after it was wrong, want 0;
| - MOVEM.W to registers through a memory handler did not sign extend:
|   reads $80xx from CIA-B SDR (unused, restored after), xx masked off;
| - BFINS with a negative bit offset known while compiling (MOVEQ just
|   before) used it as unsigned and wrote some $1FFFFFFC bytes away: run
|   this one only on a fixed build.
|
| EXT.W, BFINS and SUBA.W (from the comparison with Amiberry 8.6.1):
| - EXT.W of a constant lost the upper word of the register;
| - BFINS Dn,Dn with a field that wraps around read its source after it had
|   changed it (ARM64);
| - after such a BFINS, and a SUBA.W that passes $FFFFFFFF, the host register
|   had bits above bit 31, and used as an address it crashed uae4arm (ARM64):
|   run these two only on a fixed build.
|
| Block checksum (Amiberry b211a9f69, written anew): it was a sum and an
| xor of the code longwords, so two of them changing places went unseen
| and the old compiled code kept running after CacheClearU. Runs code until
| it is compiled, swaps two longwords, runs it again: want 5 then 1.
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

	movea.l	4,%a6
	suba.l	%a1,%a1
	jsr	-294(%a6)		| FindTask(NULL)
	movea.l	%d0,%a4
	lea	oldtrap(%pc),%a0
	move.l	50(%a4),(%a0)		| tc_TrapCode
	lea	trap(%pc),%a0
	move.l	%a0,50(%a4)

	lea	traps(%pc),%a0
	clr.l	(%a0)
	lea	r_btst(%pc),%a0
	clr.l	(%a0)+
	clr.l	(%a0)
	lea	ciabsdr(%pc),%a0
	move.b	0xbfdc00,(%a0)		| CIA-B SDR, given back at the end
	move.b	#0x80,0xbfdc00
	move.w	#499,%d7
loop:
| NEGX.B $80, X clear, Z set: $80, X N V C set, Z cleared
	move.l	#0x11111180,%d0
	move.w	#4,%ccr
	negx.b	%d0
	move.w	%ccr,%d1
	lea	r_negxb(%pc),%a0
	move.l	%d0,(%a0)+
	andi.l	#0xff,%d1
	move.l	%d1,(%a0)

| NEGX.W $8000
	move.l	#0x11118000,%d0
	move.w	#4,%ccr
	negx.w	%d0
	move.w	%ccr,%d1
	lea	r_negxw(%pc),%a0
	move.l	%d0,(%a0)+
	andi.l	#0xff,%d1
	move.l	%d1,(%a0)

| DIVSL.L $80000000 / -1: overflow, d0 and d1 kept
	move.l	#0x80000000,%d0
	move.l	#0x12345678,%d1
	moveq	#-1,%d2
	move.w	#4,%ccr			| Z: kept on the 68040/060
	divsl.l	%d2,%d1:%d0
	move.w	%ccr,%d4
	lea	r_ovf(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d1,(%a0)+
	andi.l	#0xff,%d4
	move.l	%d4,(%a0)

| DIVUL.L by zero: d0 and d1 kept, d3 set just before must survive
	bsr	clearframe
	move.l	#0x87654321,%d0
	move.l	#0x12345678,%d1
	moveq	#0,%d2
	move.l	%d7,%d3
	addq.l	#7,%d3
	move.w	#2,%ccr			| V: kept on the 68040/060
divu0:	divul.l	%d2,%d1:%d0
divu0n:	sub.l	%d7,%d3
	lea	r_du0(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d1,(%a0)+
	move.l	%d3,(%a0)
	lea	divu0(%pc),%a0
	lea	divu0n(%pc),%a1
	lea	r_du0f(%pc),%a2
	bsr	keepframe

| DIVSL.L by zero
	bsr	clearframe
	moveq	#5,%d0
	move.l	#0x12345678,%d1
	moveq	#0,%d2
	move.w	#2,%ccr			| V: kept on all of them
divs0:	divsl.l	%d2,%d1:%d0
divs0n:	lea	r_ds0(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d1,(%a0)
	lea	divs0(%pc),%a0
	lea	divs0n(%pc),%a1
	lea	r_ds0f(%pc),%a2
	bsr	keepframe

| DIVS.W overflow: d0 kept; Z of the CCR kept on the 68040/060
	move.l	#0x00100000,%d0
	moveq	#1,%d2
	move.w	#5,%ccr			| Z and C
	divs.w	%d2,%d0
	move.w	%ccr,%d4
	andi.l	#0xff,%d4
	lea	r_dws(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d4,(%a0)

| the same, N from the MOVEQ just before: it has to produce its flags
	move.l	#0x00100000,%d0
	moveq	#1,%d2
	moveq	#-1,%d3
	divs.w	%d2,%d0
	move.w	%ccr,%d4
	andi.l	#0x0f,%d4		| X is whatever it was
	lea	r_dwsn(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d4,(%a0)

| DIVS.W without overflow: -100 / 7 = -14, remainder -2
	moveq	#-100,%d0
	moveq	#7,%d2
	move.w	#7,%ccr
	divs.w	%d2,%d0
	move.w	%ccr,%d4
	andi.l	#0xff,%d4
	lea	r_dwok(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d4,(%a0)

| DIVU.W overflow, as the first one
	move.l	#0x00100000,%d0
	moveq	#1,%d2
	move.w	#5,%ccr
	divu.w	%d2,%d0
	move.w	%ccr,%d4
	andi.l	#0xff,%d4
	lea	r_dwu(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d4,(%a0)

| DIVS.W by zero
	bsr	clearframe
	moveq	#5,%d0
	moveq	#0,%d2
	move.w	#0x0b,%ccr		| N V C: N and V kept on the 68040/060
divw0:	divs.w	%d2,%d0
divw0n:	lea	r_dw0(%pc),%a0
	move.l	%d0,(%a0)
	lea	divw0(%pc),%a0
	lea	divw0n(%pc),%a1
	lea	r_dw0f(%pc),%a2
	bsr	keepframe

| BTST with no flags needed, then a call: C of the CMP must survive
	moveq	#1,%d2
	cmp.w	#250,%d7		| C set for d7 < 250
	btst	#0,%d2
	movea.w	0xbfe000,%a1		| CIA-A, through a memory handler
	scs	%d0
	cmp.w	#250,%d7
	scs	%d1
	cmp.b	%d0,%d1
	beq.s	1f
	lea	r_btst(%pc),%a0
	addq.l	#1,(%a0)
1:
| the same with BCHG
	cmp.w	#250,%d7
	bchg	#0,%d2
	movea.w	0xbfe000,%a1
	scs	%d0
	cmp.w	#250,%d7
	scs	%d1
	cmp.b	%d0,%d1
	beq.s	1f
	lea	r_bchg(%pc),%a0
	addq.l	#1,(%a0)
1:
| MOVEM.W (An),Dn through a memory handler
	lea	0xbfdc00,%a0
	move.l	#0x12345678,%d0
	movem.w	(%a0),%d0
	andi.l	#0xffffff00,%d0
	lea	r_movem(%pc),%a0
	move.l	%d0,(%a0)
| EXT.W of a constant: the upper word stays
	move.l	#0x123400f0,%d0
	move.w	#0,%ccr
	ext.w	%d0
	move.w	%ccr,%d4
	andi.l	#0xff,%d4
	lea	r_extw(%pc),%a0
	move.l	%d0,(%a0)+
	move.l	%d4,(%a0)

| BFINS into its own source, the field wraps around: without flags, with
	lea	v_bfw(%pc),%a0
	move.l	(%a0),%d0
	bfins	%d0,%d0{#28:#8}
	lea	r_bfw(%pc),%a0
	move.l	%d0,(%a0)+
	lea	v_bfw(%pc),%a1
	move.l	(%a1),%d0
	move.w	#0,%ccr
	bfins	%d0,%d0{#28:#8}
	move.w	%ccr,%d4
	andi.l	#0xff,%d4
	move.l	%d0,(%a0)+
	move.l	%d4,(%a0)

| A wrapping BFINS makes a pointer, inserting what is there already
	lea	v_ptr(%pc),%a0
	move.l	%a0,%d0
	andi.l	#0x0f,%d0
	bne.s	1f
	addq.l	#4,%a0			| the low digit must not be 0
1:	move.l	%a0,%d0
	move.l	%d0,%d2
	rol.l	#4,%d2			| low byte: low digit, high digit
	lsl.l	#4,%d0
	andi.l	#0xf0,%d0
	andi.l	#0x0f,%d2
	or.l	%d0,%d2
	move.l	%a0,%d0
	bfins	%d2,%d0{#28:#8}
	movea.l	%d0,%a1
	move.l	(%a1),%d3
	lea	r_bfp(%pc),%a0
	move.l	%d3,(%a0)

| SUBA.W past $FFFFFFFF: -4 - (-8) = 4, where ExecBase is
	lea	v_suba(%pc),%a0
	movea.l	(%a0)+,%a1
	move.w	(%a0),%d0
	suba.w	%d0,%a1
	move.l	(%a1),%d3
	sub.l	4,%d3
	lea	r_suba(%pc),%a0
	move.l	%d3,(%a0)+
	move.l	%a1,(%a0)

| BFINS with the offset -8 in a register known to the compiler
	lea	r_bfins+4(%pc),%a0
	move.l	#0x11223344,-4(%a0)
	move.l	#0x55667788,(%a0)
	moveq	#-8,%d1
	moveq	#-91,%d2		| $A5
	bfins	%d2,(%a0){%d1:8}

	dbra	%d7,loop

	move.b	ciabsdr(%pc),0xbfdc00
	move.l	oldtrap(%pc),50(%a4)

| Block checksum: run code until compiled, swap two of its longwords,
| CacheClearU, run it again: the new code must run
	lea	swapcode(%pc),%a2
	move.l	#0x70014e71,(%a2)	| moveq #1,d0; nop
	move.l	#0x70054e71,4(%a2)	| moveq #5,d0; nop
	move.w	#0x4e75,8(%a2)		| rts
	bsr	cacheclear
	move.w	#999,%d5
1:	jsr	(%a2)
	dbra	%d5,1b
	lea	r_swap(%pc),%a0
	move.l	%d0,(%a0)
	move.l	#0x70054e71,(%a2)	| the same two, swapped
	move.l	#0x70014e71,4(%a2)
	bsr	cacheclear
	move.w	#999,%d5
1:	jsr	(%a2)
	dbra	%d5,1b
	lea	r_swap+4(%pc),%a0
	move.l	%d0,(%a0)

| print the table: label, n longwords got, then what they should be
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

cacheclear:
	move.l	%a6,-(%sp)
	movea.l	4,%a6
	jsr	-636(%a6)		| CacheClearU
	movea.l	(%sp)+,%a6
	rts

| before a DIV by zero: no frame seen yet
clearframe:
	lea	f_sr(%pc),%a0
	moveq	#-1,%d0
	move.l	%d0,(%a0)+
	move.l	%d0,(%a0)+
	move.l	%d0,(%a0)
	rts

| after it: to a2 the stacked CCR, the stacked PC less the address after
| the DIV (a1) and the instruction address less that of the DIV (a0)
keepframe:
	move.l	f_sr(%pc),(%a2)+
	move.l	f_pc(%pc),%d0
	sub.l	%a1,%d0
	move.l	%d0,(%a2)+
	move.l	f_ia(%pc),%d0
	sub.l	%a0,%d0
	move.l	%d0,(%a2)
	rts

| tc_TrapCode: the trap number on top of the exception frame, supervisor mode
trap:
	movem.l	%d0/%a0,-(%sp)
	cmpi.l	#5,8(%sp)
	bne.s	1f
	lea	traps(%pc),%a0
	addq.l	#1,(%a0)
	lea	f_sr(%pc),%a0
	moveq	#0,%d0
	move.b	12+1(%sp),%d0		| CCR of the stacked SR
	move.l	%d0,(%a0)+
	move.l	12+2(%sp),(%a0)+	| PC
	move.l	12+8(%sp),(%a0)		| format $2: instruction address
	movem.l	(%sp)+,%d0/%a0
	addq.l	#4,%sp
	rte
1:	movem.l	(%sp)+,%d0/%a0
	move.l	oldtrap(%pc),-(%sp)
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
oldtrap: .long	0
f_sr:	.long	0
f_pc:	.long	0
f_ia:	.long	0
traps:	.long	0
hexbuf:	.ascii	"00000000 "
	.byte	0
	.even

table:
	.word	2, l_negxb-table, r_negxb-table
	.long	0x11111180,0x1b
	.word	2, l_negxw-table, r_negxw-table
	.long	0x11118000,0x1b
	.word	3, l_ovf-table, r_ovf-table
	.long	0x80000000,0x12345678,0x0a
	.word	3, l_du0-table, r_du0-table
	.long	0x87654321,0x12345678,7
	.word	3, l_du0f-table, r_du0f-table
	.long	0x0a,0,0
	.word	2, l_ds0-table, r_ds0-table
	.long	5,0x12345678
	.word	3, l_ds0f-table, r_ds0f-table
	.long	0x06,0,0
	.word	2, l_dws-table, r_dws-table
	.long	0x00100000,0x02
	.word	2, l_dwsn-table, r_dwsn-table
	.long	0x00100000,0x02
	.word	2, l_dwok-table, r_dwok-table
	.long	0xfffefff2,0x08
	.word	2, l_dwu-table, r_dwu-table
	.long	0x00100000,0x02
	.word	1, l_dw0-table, r_dw0-table
	.long	5
	.word	3, l_dw0f-table, r_dw0f-table
	.long	0x04,0,0
	.word	1, l_traps-table, traps-table
	.long	1500
	.word	1, l_btst-table, r_btst-table
	.long	0
	.word	1, l_bchg-table, r_bchg-table
	.long	0
	.word	1, l_movem-table, r_movem-table
	.long	0xffff8000
	.word	2, l_extw-table, r_extw-table
	.long	0x1234fff0,0x08
	.word	3, l_bfw-table, r_bfw-table
	.long	0x82345677,0x82345677,0x00
	.word	1, l_bfp-table, r_bfp-table
	.long	0x55aa1234
	.word	2, l_suba-table, r_suba-table
	.long	0,4
	.word	2, l_bfins-table, r_bfins-table
	.long	0x112233a5,0x55667788
	.word	2, l_swap-table, r_swap-table
	.long	5,1
	.word	0

r_negxb: .long	0,0
r_negxw: .long	0,0
r_ovf:	.long	0,0,0
r_du0:	.long	0,0,0
r_du0f:	.long	0,0,0
r_ds0:	.long	0,0
r_ds0f:	.long	0,0,0
r_dws:	.long	0,0
r_dwsn:	.long	0,0
r_dwok:	.long	0,0
r_dwu:	.long	0,0
r_dw0:	.long	0
r_dw0f:	.long	0,0,0
r_btst:	.long	0
r_bchg:	.long	0
r_movem: .long	0
v_bfw:	.long	0x12345678
v_ptr:	.long	0x55aa1234,0x55aa1234
v_suba:	.long	-4
	.word	-8,0
r_extw:	.long	0,0
r_bfw:	.long	0,0,0
r_bfp:	.long	0
r_suba:	.long	0,0
r_bfins: .long	0,0
r_swap:	.long	0,0
	.balign	4
swapcode: .long	0,0,0
ciabsdr: .byte	0
	.even

dosname: .asciz	"dos.library"
want:	.asciz	" want "
nl:	.byte	10,0
l_negxb: .asciz	"NEGX.B $80 res,CCR:          "
l_negxw: .asciz	"NEGX.W $8000 res,CCR:        "
l_ovf:	.asciz	"DIVSL ovf Dq,Dr,CCR (040:06):"
l_du0:	.asciz	"DIVUL /0 Dq,Dr,d3:           "
l_du0f:	.asciz	"DIVUL /0 CCR,PC,IA (040:02): "
l_ds0:	.asciz	"DIVSL /0 Dq,Dr:              "
l_ds0f:	.asciz	"DIVSL /0 CCR,PC,IA (040:02): "
l_dws:	.asciz	"DIVS.W ovf Dn,CCR (040:06):  "
l_dwsn:	.asciz	"  after MOVEQ #-1 (040:0A):  "
l_dwok:	.asciz	"DIVS.W -100/7 Dn,CCR:        "
l_dwu:	.asciz	"DIVU.W ovf Dn,CCR (040:06):  "
l_dw0:	.asciz	"DIVS.W /0 Dn:                "
l_dw0f:	.asciz	"DIVS.W /0 CCR,PC,IA (040:0A):"
l_traps: .asciz	"Divide-by-zero traps taken:  "
l_btst:	.asciz	"BTST nf, C lost (passes):    "
l_bchg:	.asciz	"BCHG nf, C lost (passes):    "
l_movem: .asciz	"MOVEM.W CIA sign extend:     "
l_extw:	.asciz	"EXT.W const Dn,CCR:          "
l_bfw:	.asciz	"BFINS wrap nf,Dn,CCR:        "
l_bfp:	.asciz	"BFINS wrap ptr (fixed only): "
l_suba:	.asciz	"SUBA.W wrap (fixed only):    "
l_bfins: .asciz	"BFINS offset -8 (fixed only):"
l_swap:	.asciz	"Code longwords swapped:      "
	.even
