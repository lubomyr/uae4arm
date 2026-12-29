| FpuStateTest - does FSAVE know that compiled code has used the FPU?
|
| Usage: FpuStateTest (from the Shell)
| Needs an FPU. Each of 1000 passes puts the FPU into its null state with
| FRESTORE, as a new task has it, runs a few FPU instructions and looks at
| the frame that FSAVE stores. A null frame there makes exec skip FP0-FP7
| at a task switch, and the task loses them.
|
| - "null frames after FPU use" wants 0. Before the fix (Amiberry c5466b905)
|   only the interpreter set the state: with the FPU JIT on, the passes after
|   the code was compiled count, most of the 1000.
| - "other frames without FPU use" wants 0 too: with no FPU instruction in
|   between the frame must stay null.
| - the last result of the calculation, 1000 + 7, to see that it ran.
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
	moveq	#0,%d5			| null frames after FPU use
	moveq	#0,%d6			| other frames without it
	move.w	#1000,%d7
loop:
	lea	nullstate(%pc),%a5
	jsr	-30(%a6)		| Supervisor
	bsr	usefpu
	lea	getstate(%pc),%a5
	jsr	-30(%a6)
	tst.l	%d0
	bne.s	1f
	addq.l	#1,%d5
1:
	lea	nullstate(%pc),%a5
	jsr	-30(%a6)
	bsr	nofpuuse
	lea	getstate(%pc),%a5
	jsr	-30(%a6)
	tst.l	%d0
	beq.s	1f
	addq.l	#1,%d6
1:
	subq.w	#1,%d7
	bne	loop

	lea	l_null(%pc),%a0
	move.l	%d5,%d0
	bsr	result
	lea	l_other(%pc),%a0
	move.l	%d6,%d0
	bsr	result
	lea	l_calc(%pc),%a0
	move.l	%d4,%d0
	bsr	result

done:
	movea.l	4,%a6
	movea.l	%a4,%a1
	jsr	-414(%a6)		| CloseLibrary
exit:
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	moveq	#0,%d0
	rts

| the FPU code under test, left with 1007 in d4
usefpu:
	move.l	#1000,%d1
	fmove.l	%d1,%fp0
	fadd.l	#7,%fp0
	fmove.l	%fp0,%d4
	rts

nofpuuse:
	move.l	#1000,%d1
	addq.l	#7,%d1
	rts

| supervisor mode: the FPU as after a reset
nullstate:
	movea.l	%sp,%a1
	clr.l	-(%sp)			| 12 bytes, as a 68060 frame has
	clr.l	-(%sp)
	clr.l	-(%sp)
	frestore (%sp)
	movea.l	%a1,%sp
	rte

| supervisor mode: d0 = 0 if FSAVE stores a null frame. The version is in the
| top byte, on a 68060 (12 bytes always) the type is in bits 8-15.
getstate:
	movea.l	%sp,%a1
	fsave	-(%sp)
	move.l	(%sp),%d0
	move.l	%a1,%d1
	sub.l	%sp,%d1
	movea.l	%a1,%sp
	cmpi.l	#12,%d1
	bne.s	1f
	andi.l	#0x0000ff00,%d0
	rte
1:	andi.l	#0xff000000,%d0
	rte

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
l_null:	.asciz	"Null frames after FPU use     (want 00000000): "
l_other: .asciz	"Other frames without FPU use  (want 00000000): "
l_calc:	.asciz	"1000 + 7                      (want 000003EF): "
	.even
