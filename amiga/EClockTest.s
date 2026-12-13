| EClockTest - checks that the E-clock of timer.device only goes forward
|
| Usage: EClockTest (from the Shell)
| Calls ReadEClock() a million times and counts the steps back and the
| jumps forward of more than 40000 ticks (about 56 ms: more than any wait
| for an interrupt or a task switch in a quiet system), and prints them
| with the largest step, the zero steps and the E-clock frequency.
|
| timer.device makes the E-clock from a CIA timer and the count of its
| overflows. With the CPU at its fastest and no JIT, the emulator runs only
| the CPU in the time left at the end of a line; CIA accesses in that time
| all came at the same CIA moment, which could confuse timer.device: steps
| back or jumps of a whole timer period. WinUAE 45c2c1e9 waits for that time
| to end before the CIA timer registers. Steps back and big jumps should be
| 0; zero steps are fine (reads within one tick).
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
	movea.l	%d0,%a5
	movea.l	%a5,%a6
	jsr	-60(%a6)		| Output
	lea	outfh(%pc),%a0
	move.l	%d0,(%a0)

	movea.l	4,%a6
	lea	timername(%pc),%a0
	lea	treq(%pc),%a1
	moveq	#0,%d0			| UNIT_MICROHZ
	moveq	#0,%d1
	jsr	-444(%a6)		| OpenDevice
	tst.l	%d0
	bne	closedos
	lea	treq(%pc),%a0
	movea.l	20(%a0),%a4		| io_Device: TimerBase

	lea	prev(%pc),%a3
	lea	cur(%pc),%a2
	movea.l	%a4,%a6
	movea.l	%a3,%a0
	jsr	-60(%a6)		| ReadEClock
	lea	freq(%pc),%a0
	move.l	%d0,(%a0)
	lea	first(%pc),%a0
	move.l	(%a3),(%a0)+
	move.l	4(%a3),(%a0)

	moveq	#0,%d4			| zero steps
	moveq	#0,%d5			| steps back
	moveq	#0,%d6			| largest step
	moveq	#0,%d3			| big jumps
	move.l	#1000000,%d7
loop:
	movea.l	%a2,%a0
	jsr	-60(%a6)		| ReadEClock
	move.l	4(%a2),%d0		| cur - prev, 64 bits
	move.l	(%a2),%d1
	sub.l	4(%a3),%d0
	move.l	(%a3),%d2
	subx.l	%d2,%d1
	tst.l	%d1			| subx only ever clears Z
	bmi.s	back
	bne.s	big			| more than 32 bits
	tst.l	%d0
	bne.s	1f
	addq.l	#1,%d4
	bra.s	next
1:	cmp.l	%d6,%d0
	bls.s	2f
	move.l	%d0,%d6
2:	cmp.l	#40000,%d0
	bls.s	next
big:	addq.l	#1,%d3
	bra.s	next
back:	addq.l	#1,%d5
next:	move.l	(%a2),(%a3)
	move.l	4(%a2),4(%a3)
	subq.l	#1,%d7
	bne.s	loop

	lea	res(%pc),%a0
	move.l	%d5,(%a0)+
	move.l	%d3,(%a0)+
	move.l	%d6,(%a0)+
	move.l	%d4,(%a0)+
	move.l	4(%a3),%d0		| ticks in all, low 32 bits
	lea	first(%pc),%a1
	sub.l	4(%a1),%d0
	move.l	%d0,(%a0)+

	movea.l	4,%a6
	lea	treq(%pc),%a1
	jsr	-450(%a6)		| CloseDevice

| print: label, number
	lea	labels(%pc),%a3
	lea	res(%pc),%a2
	moveq	#5,%d7
3:	movea.l	%a3,%a0
	bsr	print
4:	tst.b	(%a3)+			| next label
	bne.s	4b
	move.l	(%a2)+,%d0
	bsr	printdec
	lea	nl(%pc),%a0
	bsr	print
	subq.w	#1,%d7
	bne.s	3b
	movea.l	%a3,%a0			| "E-clock Hz:"
	bsr	print
	move.l	freq(%pc),%d0
	bsr	printdec
	lea	nl(%pc),%a0
	bsr	print

closedos:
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

| print d0 in decimal, unsigned
printdec:
	movem.l	%d0-%d2/%a0,-(%sp)
	lea	decend(%pc),%a0
	clr.b	-(%a0)
1:	move.l	%d0,%d1			| d0 / 10 in two 16 bit steps
	clr.w	%d1
	swap	%d1
	divu	#10,%d1			| high word
	move.w	%d1,%d2
	swap	%d2
	move.w	%d0,%d1
	divu	#10,%d1			| remainder:low word
	move.w	%d1,%d2
	move.l	%d2,%d0			| quotient
	swap	%d1			| remainder
	addi.b	#'0',%d1
	move.b	%d1,-(%a0)
	tst.l	%d0
	bne.s	1b
	bsr	print
	movem.l	(%sp)+,%d0-%d2/%a0
	rts

	.even
outfh:	.long	0
freq:	.long	0
treq:	.space	40			| struct timerequest
prev:	.long	0,0
cur:	.long	0,0
first:	.long	0,0
res:	.long	0,0,0,0,0
decbuf:	.space	12
decend:
dosname: .asciz	"dos.library"
timername: .asciz "timer.device"
nl:	.byte	10,0
labels:
	.asciz	"Steps back (want 0):       "
	.asciz	"Jumps > 40000 (want 0):    "
	.asciz	"Largest step forward:      "
	.asciz	"Zero steps:                "
	.asciz	"Ticks in all:              "
	.asciz	"E-clock Hz:                "
	.even
