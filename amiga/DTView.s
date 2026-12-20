| DTView - shows a picture in a window on an RTG Workbench, read by the
| Amiga's own datatypes: whatever datatypes are installed (ILBM, JPEG, PNG,
| GIF, BMP, ...). It needs nothing of uae4arm: it runs on any Amiga with OS 3.0 or
| later, a 68020 or better, Picasso96 and picture.datatype 43 or later
| (OS 3.5 and up, or a V43 one put in), the Workbench screen RTG with 16 or
| 32 bits.
|
| The way HostView does it: buttons in the bottom border go to the pictures
| before and after it in its drawer, by name, and ask for another file;
| the cursor keys and space do the same. A button with four corners in the
| title bar, left of the zoom gadget, the key F, or the parameter
| FULLSCREEN show the picture on a screen of its own, in the largest RTG
| mode of the Workbench's proportions - the same for every picture, so
| going from one to the next is quick. On uae4arm the proportions are those
| of the device (or the monitor) as it is held, also when it
| is turned, so that the picture fills it. With
| USEAUTOMODE each picture gets an RTG mode of those proportions near its
| size. There the left button goes to the
| picture before on the left half of the screen, to the next on the right
| half; the right button or Esc go back to the window, or end it after
| FULLSCREEN, and F changes over.
|
| Usage: DTView [<file>] [FULLSCREEN] [USEAUTOMODE]
| Without a file - from the Shell, or started from its icon - it asks for one
| with the file requester of asl.library. Set as the default tool of a
| picture's icon, a double click on the picture shows it.
|
| The datatype decodes the picture once, into a buffer of 32 bit ARGB pixels
| read with PDTM_READPIXELARRAY; the object goes right after. Each time the
| window is drawn the 68k scales it to the size shown, nearest pixel, in the
| shape of the picture with black bars, and p96WritePixelArray() puts it in
| the window in the screen's format.
|
| Built with GNU as for the 68020 into a plain binary, made an Amiga
| executable by hunk.py - see build.sh. All code is PC relative, so the hunk
| needs no relocation: the pointers in the tag lists are filled in at run
| time.
|
| Registers kept: a3 the window, a5 DOSBase, d6 the WBStartup message (0
| from the Shell), d7 the return code.

	.set	P96BMA_BYTESPERPIXEL, 5
	.set	P96BMA_ISP96, 8
	.set	RGBFB_A8R8G8B8, 6

	.set	DTST_FILE, 2
	.set	GID_PICTURE, 0x70696374	| 'pict'
	.set	PDTA_BitMapHeader, 0x800010C9
	.set	PDTA_Remap, 0x800010D3
	.set	PDTA_DestMode, 0x800010FB
	.set	PMODE_V43, 1
	.set	DTM_PROCLAYOUT, 0x602
	.set	PDTM_READPIXELARRAY, 0x661
	.set	PBPAFMT_ARGB, 2

	.set	IDCMP_NEWSIZE, 0x2
	.set	IDCMP_REFRESHWINDOW, 0x4
	.set	IDCMP_MOUSEBUTTONS, 0x8
	.set	IDCMP_GADGETUP, 0x40
	.set	IDCMP_CLOSEWINDOW, 0x200
	.set	IDCMP_VANILLAKEY, 0x200000
	.set	IDCMP_RAWKEY, 0x400
	.set	IDCMP_INTUITICKS, 0x400000

	.set	GA_RelRight, 0x80030002
	.set	GA_RelBottom, 0x80030004
	.set	GA_Image, 0x8003000A
	.set	GA_ID, 0x80030010
	.set	GA_RelVerify, 0x80030016
	.set	GA_BottomBorder, 0x8003001B
	.set	GA_Previous, 0x8003001F
	.set	GA_Top, 0x80030003
	.set	GA_TopBorder, 0x8003001A
	.set	IA_Width, 0x80020003
	.set	IA_Height, 0x80020004
	.set	SYSIA_Size, 0x8002000B
	.set	SYSIA_Which, 0x8002000D
	.set	SYSIA_DrawInfo, 0x80020018

	.set	GAD_OPEN, 3
	.set	GAD_PREV, 4
	.set	GAD_NEXT, 5
	.set	GAD_FULL, 6

| vars
	.set	INTUITIONBASE, 0
	.set	P96BASE, 4
	.set	GFXBASE, 8
	.set	DTBASE, 12
	.set	PICTBASE, 16		| picture.datatype, kept open for its version
	.set	ASLBASE, 20
	.set	TASK, 24
	.set	OLDDIR, 28
	.set	DIRCHANGED, 32
	.set	NAME, 36
	.set	SCREEN, 40
	.set	DRAWINFO, 44
	.set	IMGSIZE, 48		| the images - of the size gadget, for its
	.set	IMGPREV, 52		| size - and the gadgets, linked in this order
	.set	IMGNEXT, 56
	.set	IMGOPEN, 60
	.set	GADPREV, 64
	.set	GADNEXT, 68
	.set	GADOPEN, 72
	.set	IMGFULL, 76		| the button for the full screen, its image's
	.set	GADFULL, 80		| class
	.set	FULLCLASS, 84
	.set	SIZEW, 88
	.set	SIZEH, 92
	.set	PREVW, 96
	.set	NEXTW, 100
	.set	OPENW, 104
	.set	FULLW, 108
	.set	STORE, 112		| for GetAttr()
	.set	PIXELS, 116		| the picture: ARGB, PICW x PICH
	.set	PICW, 120
	.set	PICH, 124
	.set	SCALED, 128		| the picture as it is drawn, and the source
	.set	SCALEDSIZE, 132		| offsets of its columns after it
	.set	FULLSCR, 136		| the screen of its own, while it is shown
	.set	WBWIN, 140		| and the window on Workbench behind it
	.set	STARTFULL, 144		| the parameter FULLSCREEN
	.set	AUTOMODE, 148		| the parameter USEAUTOMODE
	.set	DEVICE, 152		| width << 16 | height of uae4arm's device, or 0
	.set	HELD, 156		| DEVICE as the screen of its own was opened for
	.set	VARSIZE, 160

	.set	HOSTVIDEO, 202		| uaelib function of uae4arm
	.set	HV_NATIVE, 25		| the size of RTG mode its screen shows 1:1
	.set	HV_NATIVE_VERSION, 11	| the version of the host's side that has it
	.set	HV_DEVICE, 31		| that, turned as the device is held

| With DEBUG set (--defsym DEBUG=1) it tells in the Shell how far it got
	.macro	dbg msg
	.ifdef	DEBUG
	movem.l	%d0-%d1/%a0-%a1,-(%sp)
	bra.s	.Ldbgcode\@
.Ldbgtext\@:	.asciz	"\msg\n"
	.even
.Ldbgcode\@:
	lea	.Ldbgtext\@(%pc),%a0
	bsr.w	print
	movem.l	(%sp)+,%d0-%d1/%a0-%a1
	.endif
	.endm

	.text
	.globl	_start

_start:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	movea.l	%a0,%a2			| arguments
	move.l	%d0,%d3			| and their length
	moveq	#0,%d6
	moveq	#20,%d7			| return code
	suba.l	%a3,%a3
	suba.l	%a5,%a5
	lea	vars(%pc),%a0
	moveq	#VARSIZE/4-1,%d0
1:	clr.l	(%a0)+
	dbra	%d0,1b

| From Workbench there is no CLI, and a WBStartup message to take and give back
	movea.l	4,%a6
	suba.l	%a1,%a1
	jsr	-294(%a6)		| FindTask(NULL)
	lea	vars(%pc),%a0
	move.l	%d0,TASK(%a0)
	movea.l	%d0,%a1
	tst.l	172(%a1)		| pr_CLI
	bne.s	opendos
	lea	92(%a1),%a0		| pr_MsgPort
	jsr	-384(%a6)		| WaitPort
	lea	vars(%pc),%a0
	movea.l	TASK(%a0),%a0
	lea	92(%a0),%a0
	jsr	-372(%a6)		| GetMsg
	move.l	%d0,%d6

opendos:
	lea	dosname(%pc),%a1
	moveq	#0,%d0
	jsr	-552(%a6)		| OpenLibrary
	tst.l	%d0
	beq.w	exit
	movea.l	%d0,%a5			| DOSBase
	lea	intuiname(%pc),%a1
	moveq	#39,%d0
	jsr	-552(%a6)		| OpenLibrary
	lea	vars(%pc),%a0
	move.l	%d0,INTUITIONBASE(%a0)
	bne.s	1f
	lea	msg_nointuition(%pc),%a0
	bsr.w	printmsg
	bra.w	closeall
| A 68020 at least: the code has its instructions
1:	btst	#1,297(%a6)		| AttnFlags & AFF_68020
	bne.s	1f
	lea	msg_no020(%pc),%a0
	bra.w	failed
1:	lea	gfxname(%pc),%a1
	moveq	#39,%d0
	jsr	-552(%a6)		| OpenLibrary
	lea	vars(%pc),%a0
	move.l	%d0,GFXBASE(%a0)
	lea	msg_nointuition(%pc),%a0
	beq.w	failed
	lea	p96name(%pc),%a1
	moveq	#2,%d0
	jsr	-552(%a6)		| OpenLibrary
	lea	vars(%pc),%a0
	move.l	%d0,P96BASE(%a0)
	lea	msg_nop96(%pc),%a0
	beq.w	failed
	lea	dtname(%pc),%a1
	moveq	#39,%d0
	jsr	-552(%a6)		| OpenLibrary
	lea	vars(%pc),%a0
	move.l	%d0,DTBASE(%a0)
	lea	msg_nodt(%pc),%a0
	beq.w	failed
| The pixels come only from a V43 picture.datatype
	lea	pictname(%pc),%a1
	moveq	#43,%d0
	jsr	-552(%a6)		| OpenLibrary
	lea	vars(%pc),%a0
	move.l	%d0,PICTBASE(%a0)
	lea	msg_nopict(%pc),%a0
	beq.w	failed
	dbg	"libraries open"
	tst.l	%d6
	beq.w	shellargs

| From Workbench: the second argument is the file, if there is one
	movea.l	%d6,%a0
	cmp.l	#2,28(%a0)		| sm_NumArgs
	blt.w	askfirst
	movea.l	36(%a0),%a0		| sm_ArgList
	move.l	8(%a0),%d1		| wa_Lock of the file's drawer
	move.l	12(%a0),-(%sp)		| wa_Name
	movea.l	%a5,%a6
	jsr	-126(%a6)		| CurrentDir
	lea	vars(%pc),%a0
	move.l	%d0,OLDDIR(%a0)
	move.l	#1,DIRCHANGED(%a0)
	move.l	(%sp)+,NAME(%a0)
	bra.w	havename

| From the Shell: the first argument, in quotes if it has spaces
shellargs:
	tst.l	%d3
	beq.w	shellend
	move.b	(%a2),%d0
	cmp.b	#' ',%d0
	beq.s	nextspace
	cmp.b	#9,%d0
	bne.s	namestart
nextspace:
	addq.l	#1,%a2
	subq.l	#1,%d3
	bra.s	shellargs
namestart:
	cmp.b	#10,%d0
	beq.w	shellend
	moveq	#' ',%d1		| what ends the name
	cmp.b	#'"',%d0
	bne.s	nameset
	addq.l	#1,%a2
	subq.l	#1,%d3
	moveq	#'"',%d1
nameset:
	movea.l	%a2,%a1			| the name starts here
nameloop:
	tst.l	%d3
	beq.s	nameend
	move.b	(%a2),%d0
	cmp.b	%d1,%d0
	beq.s	nameend
	cmp.b	#10,%d0
	beq.s	nameend
	addq.l	#1,%a2
	subq.l	#1,%d3
	bra.s	nameloop
nameend:
	clr.b	(%a2)
	cmpa.l	%a1,%a2
	beq.w	askfirst
| Any order: the file, FULLSCREEN and USEAUTOMODE
	tst.l	%d3
	beq.s	1f
	addq.l	#1,%a2
	subq.l	#1,%d3
1:	lea	fullword(%pc),%a0
	bsr.w	isword
	bne.s	2f
	lea	vars(%pc),%a0
	move.l	#1,STARTFULL(%a0)
	bra.w	shellargs
2:	lea	automodeword(%pc),%a0
	bsr.w	isword
	bne.s	3f
	lea	vars(%pc),%a0
	move.l	#1,AUTOMODE(%a0)
	bra.w	shellargs
3:	lea	vars(%pc),%a0
	move.l	%a1,NAME(%a0)
	cmp.b	#'?',(%a1)		| "DTView ?"
	bne.w	shellargs
	tst.b	1(%a1)
	bne.w	shellargs
	lea	msg_usage(%pc),%a0
	bsr.w	reportraw
	moveq	#0,%d7
	bra.w	closeall
shellend:
	lea	vars(%pc),%a0
	tst.l	NAME(%a0)
	bne.s	havename

askfirst:
	bsr.w	askfile
	tst.l	%d0
	bmi.s	noasl
	bne.s	havename
	moveq	#0,%d7			| cancelled
	bra.w	closeall
noasl:
	lea	msg_noasl(%pc),%a0
	bra.w	failed

havename:
	dbg	"name"
	bsr.w	setdrawer
	bsr.w	loadpic
	dbg	"loaded"
	tst.l	%d0
	bmi.w	failed			| %a0 tells why

| The screen, its DrawInfo for the images, and the gadgets of the border
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	suba.l	%a0,%a0
	jsr	-510(%a6)		| LockPubScreen(NULL)
	move.l	%d0,SCREEN(%a2)
	bne.s	havescreen
	lea	msg_nowindow(%pc),%a0
	bra.w	failed
havescreen:
	bsr.w	screenformat
	tst.l	%d0
	bgt.s	1f
	lea	msg_notrtg(%pc),%a0
	beq.w	failed
	lea	msg_format(%pc),%a0
	bra.w	failed
1:	movea.l	SCREEN(%a2),%a0
	jsr	-690(%a6)		| GetScreenDrawInfo
	move.l	%d0,DRAWINFO(%a2)
	dbg	"screen"
	bsr.w	makegadgets
	dbg	"gadgets"
	tst.l	%d0
	bne.s	havegadgets
	lea	msg_nowindow(%pc),%a0
	bra.w	failed

| The window, at the size of the picture
havegadgets:
	bsr.w	fitsize
	lea	wintags(%pc),%a1
	move.l	%d1,4(%a1)		| WA_InnerWidth
	move.l	%d2,12(%a1)		| WA_InnerHeight
	bsr.w	maketitle
	lea	wintags(%pc),%a1
	lea	titlebuf(%pc),%a0
	move.l	%a0,20(%a1)		| WA_Title
	move.l	SCREEN(%a2),36(%a1)	| WA_PubScreen
	move.l	GADPREV(%a2),44(%a1)	| WA_Gadgets
| The zoom gadget's other size: the screen below its title bar
	lea	zoombox(%pc),%a0
	move.l	%a0,52(%a1)		| WA_Zoom
	movea.l	SCREEN(%a2),%a1
	clr.w	(%a0)			| left
	moveq	#0,%d0
	move.b	30(%a1),%d0		| sc_BarHeight
	addq.w	#1,%d0
	move.w	%d0,2(%a0)		| top
	move.w	12(%a1),4(%a0)		| width: sc_Width
	move.w	14(%a1),%d1		| sc_Height
	sub.w	%d0,%d1
	move.w	%d1,6(%a0)		| height
	movea.l	INTUITIONBASE(%a2),%a6
	suba.l	%a0,%a0
	lea	wintags(%pc),%a1
	jsr	-606(%a6)		| OpenWindowTagList
	movea.l	%d0,%a3
	tst.l	%d0
	bne.s	havewindow
	lea	msg_nowindow(%pc),%a0
	bra.w	failed

havewindow:
	dbg	"window"
	lea	vars(%pc),%a2		| the title bar's button before the
	movea.l	INTUITIONBASE(%a2),%a6	| window's own gadgets
	movea.l	%a3,%a0
	movea.l	GADFULL(%a2),%a1
	moveq	#0,%d0
	moveq	#1,%d1
	suba.l	%a2,%a2
	jsr	-438(%a6)		| AddGList
	lea	vars(%pc),%a2
	movea.l	GADFULL(%a2),%a0
	movea.l	%a3,%a1
	suba.l	%a2,%a2
	moveq	#1,%d0
	jsr	-432(%a6)		| RefreshGList
	bsr.w	draw
	lea	vars(%pc),%a2
	tst.l	STARTFULL(%a2)
	beq.s	mainloop
	bsr.w	fullon

| Waits for the window, or Ctrl-C
mainloop:
	movea.l	4,%a6
	moveq	#0,%d0
	movea.l	86(%a3),%a0		| wd_UserPort
	move.b	15(%a0),%d1		| mp_SigBit
	bset	%d1,%d0
	bset	#12,%d0			| SIGBREAKF_CTRL_C
	jsr	-318(%a6)		| Wait
	btst	#12,%d0
	bne.w	quit

msgloop:
	movea.l	4,%a6
	movea.l	86(%a3),%a0		| wd_UserPort
	jsr	-372(%a6)		| GetMsg
	tst.l	%d0
	beq.s	mainloop
	movea.l	%d0,%a1
	move.l	20(%a1),%d2		| im_Class
	move.w	24(%a1),%d3		| im_Code
	movea.l	28(%a1),%a2		| im_IAddress
	move.w	32(%a1),%d4		| im_MouseX
	ext.l	%d4
	jsr	-378(%a6)		| ReplyMsg
	cmp.l	#IDCMP_CLOSEWINDOW,%d2
	beq.w	quit
	cmp.l	#IDCMP_NEWSIZE,%d2
	bne.s	notsize
	bsr.w	draw
	bra.s	msgloop
notsize:
	cmp.l	#IDCMP_REFRESHWINDOW,%d2
	bne.s	notrefresh
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	%a3,%a0
	jsr	-354(%a6)		| BeginRefresh
	bsr.w	draw
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	%a3,%a0
	moveq	#1,%d0
	jsr	-366(%a6)		| EndRefresh
	bra.s	msgloop
notrefresh:
	cmp.l	#IDCMP_INTUITICKS,%d2
	bne.s	1f
	bsr.w	lookturned
	bra.w	msgloop
1:	cmp.l	#IDCMP_GADGETUP,%d2
	bne.s	notup
	move.w	38(%a2),%d0		| gg_GadgetID
	moveq	#-1,%d1			| the picture before
	cmp.w	#GAD_PREV,%d0
	beq.s	1f
	moveq	#1,%d1			| the one after
	cmp.w	#GAD_NEXT,%d0
	bne.s	2f
1:	move.l	%d1,%d0
	bsr.w	nextfile
	bra.w	msgloop
2:	cmp.w	#GAD_FULL,%d0
	beq.w	doswitch
	cmp.w	#GAD_OPEN,%d0
	bne.w	msgloop
	bsr.w	newfile
	bra.w	msgloop
notup:
	cmp.l	#IDCMP_RAWKEY,%d2
	bne.s	notraw
	moveq	#1,%d0
	cmp.w	#0x4E,%d3		| cursor right: the next picture
	beq.s	1f
	moveq	#-1,%d0
	cmp.w	#0x4F,%d3		| cursor left: the one before
	bne.w	msgloop
1:	bsr.w	nextfile
	bra.w	msgloop
notraw:
| On the screen of its own: the left button goes to the picture before on the
| left half of the screen, to the next on the right half; the right one back,
| as Esc
	cmp.l	#IDCMP_MOUSEBUTTONS,%d2
	bne.s	notmouse
	cmp.w	#0xE9,%d3		| MENUUP
	beq.s	goback
	cmp.w	#0xE8,%d3		| SELECTUP
	bne.w	msgloop
	moveq	#0,%d1
	move.w	8(%a3),%d1		| wd_Width
	lsr.l	#1,%d1
	moveq	#1,%d0
	cmp.l	%d1,%d4
	bge.s	1f
	moveq	#-1,%d0
1:	bsr.w	nextfile
	bra.w	msgloop
notmouse:
	cmp.l	#IDCMP_VANILLAKEY,%d2
	bne.w	msgloop
	cmp.b	#27,%d3			| Esc
	bne.s	1f
| Back: to the window it came from; started on the screen, or in the window,
| it ends
goback:
	lea	vars(%pc),%a2
	tst.l	FULLSCR(%a2)
	beq.w	quit
	tst.l	STARTFULL(%a2)
	bne.w	quit
	bra.s	doswitch
1:	move.b	%d3,%d0
	and.b	#0xDF,%d0
	cmp.b	#'F',%d0
	beq.s	doswitch
	cmp.b	#' ',%d3
	bne.w	msgloop
	moveq	#1,%d0			| space: the next picture
	bsr.w	nextfile
	bra.w	msgloop

doswitch:
	lea	vars(%pc),%a2
	tst.l	FULLSCR(%a2)
	bne.s	1f
	bsr.w	fullon
	bra.w	msgloop
1:	bsr.w	fulloff
	bra.w	msgloop

failed:
	bsr.w	report
	moveq	#10,%d7
	bra.s	closeall
quit:
	moveq	#0,%d7

closeall:
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	move.l	%a3,%d0
	beq.s	2f
	tst.l	FULLSCR(%a2)
	beq.s	1f
	bsr.w	closefull
1:	movea.l	%a3,%a0
	jsr	-72(%a6)		| CloseWindow
| The gadgets, then the images, now that no window has them
2:	lea	GADOPEN+4(%a2),%a3
	moveq	#6,%d2			| IMGSIZE to GADOPEN
3:	move.l	-(%a3),%d0
	beq.s	4f
	movea.l	%d0,%a0
	jsr	-642(%a6)		| DisposeObject
4:	dbra	%d2,3b
	move.l	GADFULL(%a2),%d0
	beq.s	4f
	movea.l	%d0,%a0
	jsr	-642(%a6)		| DisposeObject
4:	move.l	IMGFULL(%a2),%d0
	beq.s	4f
	movea.l	%d0,%a0
	jsr	-642(%a6)		| DisposeObject
4:	move.l	FULLCLASS(%a2),%d0
	beq.s	4f
	movea.l	%d0,%a0
	jsr	-714(%a6)		| FreeClass
4:	move.l	DRAWINFO(%a2),%d0
	beq.s	5f
	movea.l	%d0,%a1
	movea.l	SCREEN(%a2),%a0
	jsr	-696(%a6)		| FreeScreenDrawInfo
5:	move.l	SCREEN(%a2),%d0
	beq.s	6f
	movea.l	%d0,%a1
	suba.l	%a0,%a0
	jsr	-516(%a6)		| UnlockPubScreen
6:	movea.l	4,%a6
	move.l	PIXELS(%a2),%d0
	beq.s	7f
	movea.l	%d0,%a1
	jsr	-690(%a6)		| FreeVec
7:	move.l	SCALED(%a2),%d0
	beq.s	7f
	movea.l	%d0,%a1
	jsr	-690(%a6)		| FreeVec
7:	tst.l	DIRCHANGED(%a2)
	beq.s	8f
	move.l	OLDDIR(%a2),%d1
	movea.l	%a5,%a6
	jsr	-126(%a6)		| CurrentDir
	movea.l	4,%a6
| The libraries, from ASLBASE down to P96BASE, then intuition
8:	lea	ASLBASE+4(%a2),%a3
	moveq	#4,%d2
9:	move.l	-(%a3),%d0
	beq.s	10f
	movea.l	%d0,%a1
	jsr	-414(%a6)		| CloseLibrary
10:	dbra	%d2,9b
	move.l	INTUITIONBASE(%a2),%d0
	beq.s	11f
	movea.l	%d0,%a1
	jsr	-414(%a6)		| CloseLibrary
11:	movea.l	%a5,%a1
	jsr	-414(%a6)		| CloseLibrary
exit:
	tst.l	%d6
	beq.s	done
	movea.l	4,%a6
	jsr	-132(%a6)		| Forbid: Workbench unloads us once replied
	movea.l	%d6,%a1
	jsr	-378(%a6)		| ReplyMsg
done:
	move.l	%d7,%d0
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| Reads the picture in NAME with its datatype into a buffer of ARGB pixels,
| which takes the place of the one before. %d0: 1, or -1 with the reason in
| %a0, the picture before kept.
loadpic:
	movem.l	%d2-%d5/%a2-%a3/%a6,-(%sp)
	lea	vars(%pc),%a2
| A picture at all: the datatype's group
	move.l	NAME(%a2),%d1
	moveq	#-2,%d2			| ACCESS_READ
	movea.l	%a5,%a6
	jsr	-84(%a6)		| Lock
	move.l	%d0,%d4
	lea	msg_notfound(%pc),%a0
	beq.w	load_fail
	movea.l	DTBASE(%a2),%a6
	moveq	#DTST_FILE,%d0
	movea.l	%d4,%a0
	suba.l	%a1,%a1
	jsr	-36(%a6)		| ObtainDataTypeA
	move.l	%d0,%d3
	move.l	%d4,%d1
	movea.l	%a5,%a6
	jsr	-90(%a6)		| UnLock
	lea	msg_unknown(%pc),%a0
	tst.l	%d3
	beq.w	load_fail
	movea.l	%d3,%a0
	movea.l	28(%a0),%a0		| dtn_Header
	move.l	16(%a0),%d4		| dth_GroupID
	movea.l	(%a0),%a0		| dth_Name: what DEVS:DataTypes calls it,
	lea	newdtname(%pc),%a1	| the picture's once it is read
	bsr.w	copydtname
	movea.l	DTBASE(%a2),%a6
	movea.l	%d3,%a0
	jsr	-42(%a6)		| ReleaseDataType
	dbg	"datatype"
	lea	msg_notpicture(%pc),%a0
	cmp.l	#GID_PICTURE,%d4
	bne.w	load_fail
| The object, in V43 mode: its pixels as they are, not fitted to a screen
	move.l	NAME(%a2),%d0
	lea	dttags(%pc),%a0
	jsr	-48(%a6)		| NewDTObjectA
	move.l	%d0,%d5
	.ifdef	DEBUG
	bne.s	1f
	movea.l	%a5,%a6
	jsr	-132(%a6)		| IoErr
	lea	linebuf(%pc),%a0
	bsr.w	putdec
	move.b	#10,(%a0)+
	clr.b	(%a0)
	lea	linebuf(%pc),%a0
	bsr.w	print
	movea.l	DTBASE(%a2),%a6
1:	tst.l	%d5
	.endif
	dbg	"object"
	lea	msg_cannot(%pc),%a0
	tst.l	%d5
	beq.w	load_fail
	movea.l	%d5,%a0
	suba.l	%a1,%a1
	suba.l	%a2,%a2
	lea	layoutmsg(%pc),%a3
	jsr	-90(%a6)		| DoDTMethodA: DTM_PROCLAYOUT
	dbg	"layout"
	lea	vars(%pc),%a2
	lea	STORE(%a2),%a0
	clr.l	(%a0)
	lea	bmhtags(%pc),%a1
	move.l	%a0,4(%a1)
	movea.l	%d5,%a0
	move.l	%a2,-(%sp)
	movea.l	%a1,%a2
	jsr	-66(%a6)		| GetDTAttrsA
	movea.l	(%sp)+,%a2
	move.l	STORE(%a2),%d0
	lea	msg_cannot(%pc),%a0
	beq.w	load_dispose
	movea.l	%d0,%a0
	moveq	#0,%d2
	move.w	(%a0),%d2		| bmh_Width
	moveq	#0,%d3
	move.w	2(%a0),%d3		| bmh_Height
	lea	msg_cannot(%pc),%a0
	tst.l	%d2
	beq.w	load_dispose
	tst.l	%d3
	beq.w	load_dispose
| Its pixels
	move.l	%d2,%d0
	mulu.l	%d3,%d0
	lsl.l	#2,%d0
	moveq	#0,%d1			| MEMF_ANY
	movea.l	4,%a6
	jsr	-684(%a6)		| AllocVec
	move.l	%d0,%d4
	lea	msg_nopicmem(%pc),%a0
	beq.w	load_dispose
	lea	pixelmsg(%pc),%a1
	move.l	%d4,4(%a1)		| pbpa_PixelData
	move.l	%d2,%d0
	lsl.l	#2,%d0
	move.l	%d0,12(%a1)		| pbpa_PixelArrayMod
	move.l	%d2,24(%a1)		| pbpa_Width
	move.l	%d3,28(%a1)		| pbpa_Height
	movea.l	%d5,%a0
	dbg	"pixels: memory"
	bsr.w	domethod		| PDTM_READPIXELARRAY
	dbg	"pixels read"
| The object goes; the new pixels take the old ones' place
	movea.l	DTBASE(%a2),%a6
	movea.l	%d5,%a0
	jsr	-54(%a6)		| DisposeDTObject
	movea.l	4,%a6
	move.l	PIXELS(%a2),%d0
	beq.s	1f
	movea.l	%d0,%a1
	jsr	-690(%a6)		| FreeVec
1:	move.l	%d4,PIXELS(%a2)
	move.l	%d2,PICW(%a2)
	move.l	%d3,PICH(%a2)
	lea	newdtname(%pc),%a0
	lea	picdtname(%pc),%a1
	bsr.w	copydtname
	moveq	#1,%d0
	bra.s	load_end
load_dispose:
	move.l	%a0,-(%sp)
	movea.l	DTBASE(%a2),%a6
	movea.l	%d5,%a0
	jsr	-54(%a6)		| DisposeDTObject
	movea.l	(%sp)+,%a0
load_fail:
	moveq	#-1,%d0
load_end:
	movem.l	(%sp)+,%d2-%d5/%a2-%a3/%a6
	rts

| Calls the dispatcher of the object %a0's class with the message %a1, as
| amiga.lib's DoMethodA(); %d0 what it gives back
domethod:
	movem.l	%a2/%a6,-(%sp)
	movea.l	%a0,%a2			| the object
	movea.l	-4(%a2),%a0		| its class: in front of it, o_Class
	movea.l	8(%a0),%a6		| cl_Dispatcher.h_Entry
	jsr	(%a6)
	movem.l	(%sp)+,%a2/%a6
	rts

| The file requester: %d0 the name (in pathbuf, and in NAME), 0 when
| cancelled, -1 without asl.library
askfile:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	move.l	ASLBASE(%a2),%d0
	bne.s	1f
	movea.l	4,%a6
	lea	aslname(%pc),%a1
	moveq	#36,%d0
	jsr	-552(%a6)		| OpenLibrary
	move.l	%d0,ASLBASE(%a2)
	beq.w	askfile_noasl
1:	movea.l	%d0,%a6
	lea	asltags(%pc),%a0
	lea	title(%pc),%a1
	move.l	%a1,4(%a0)		| ASLFR_TitleText
	lea	pattern(%pc),%a1
	move.l	%a1,20(%a0)		| ASLFR_InitialPattern
	move.l	%a3,36(%a0)		| ASLFR_Window: ours, once it is open
	lea	drawerbuf(%pc),%a1
	move.l	%a1,44(%a0)		| ASLFR_InitialDrawer: the last file's
	moveq	#0,%d0			| ASL_FileRequest
	jsr	-48(%a6)		| AllocAslRequest
	tst.l	%d0
	beq.s	askfile_noasl
	move.l	%d0,%d4
	movea.l	%d0,%a0
	suba.l	%a1,%a1
	jsr	-60(%a6)		| AslRequest
	tst.l	%d0
	beq.s	askfile_cancel
	movea.l	%d4,%a0
	movea.l	4(%a0),%a1		| rf_File
	tst.b	(%a1)
	beq.s	askfile_cancel
| The path: the drawer, then the file added to it
	movea.l	8(%a0),%a1		| rf_Dir
	lea	pathbuf(%pc),%a0
	move.w	#PATHSIZE-2,%d0
2:	move.b	(%a1)+,(%a0)+
	dbeq	%d0,2b
	clr.b	-1(%a0)
	lea	pathbuf(%pc),%a0
	move.l	%a0,%d1
	movea.l	%d4,%a0
	move.l	4(%a0),%d2		| rf_File
	move.l	#PATHSIZE,%d3
	move.l	%a6,-(%sp)
	movea.l	%a5,%a6
	jsr	-882(%a6)		| AddPart
	movea.l	(%sp)+,%a6
	movea.l	%d4,%a0
	jsr	-54(%a6)		| FreeAslRequest
	lea	pathbuf(%pc),%a0
	move.l	%a0,NAME(%a2)
	bsr.s	setdrawer
	lea	pathbuf(%pc),%a0
	move.l	%a0,%d0
	bra.s	askfile_end
askfile_cancel:
	movea.l	%d4,%a0
	jsr	-54(%a6)		| FreeAslRequest
	moveq	#0,%d0
	bra.s	askfile_end
askfile_noasl:
	moveq	#-1,%d0
askfile_end:
	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| The drawer of the file in NAME, for the file requester to start in
setdrawer:
	movem.l	%d2/%a6,-(%sp)
	lea	vars(%pc),%a0
	movea.l	NAME(%a0),%a1
	lea	drawerbuf(%pc),%a0
	move.w	#PATHSIZE-2,%d0
1:	move.b	(%a1)+,(%a0)+
	dbeq	%d0,1b
	clr.b	-1(%a0)
	lea	drawerbuf(%pc),%a0
	move.l	%a0,%d1
	movea.l	%a5,%a6
	jsr	-876(%a6)		| PathPart
	movea.l	%d0,%a0
	clr.b	(%a0)
	movem.l	(%sp)+,%d2/%a6
	rts

| Another file, asked for, in the same window
newfile:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	bsr.w	askfile
	tst.l	%d0
	bmi.s	newfile_noasl
	beq.s	newfile_end
	bra.s	newfile_open
| The file in NAME in the same window, or on the same screen of its own
opennew:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
newfile_open:
	bsr.w	loadpic
	tst.l	%d0
	bpl.s	1f
	bsr.w	report			| the picture before stays
	bra.s	newfile_end
1:	lea	vars(%pc),%a2
	tst.l	FULLSCR(%a2)		| the window waits until it is back
	beq.s	2f
	bsr.w	fullrefit		| the mode for it as the device is held now
	bra.s	3f
2:	bsr.w	fitwindow
3:	bsr.w	draw
	bra.s	newfile_end
newfile_noasl:
	lea	msg_noasl(%pc),%a0
	bsr.w	report
newfile_end:
	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| The title of the file now, and the window at its size, where that fits on
| the screen
fitwindow:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	bsr.w	maketitle
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	%a3,%a0
	lea	titlebuf(%pc),%a1
	movea.l	#-1,%a2			| the screen's title stays
	jsr	-276(%a6)		| SetWindowTitles
	bsr.w	fitsize
	moveq	#0,%d0
	move.b	54(%a3),%d0		| wd_BorderLeft
	add.l	%d0,%d1
	move.b	56(%a3),%d0		| wd_BorderRight
	add.l	%d0,%d1
	move.b	55(%a3),%d0		| wd_BorderTop
	add.l	%d0,%d2
	move.b	57(%a3),%d0		| wd_BorderBottom
	add.l	%d0,%d2
	move.l	%d2,%d3			| height
	move.l	%d1,%d2			| width
	lea	vars(%pc),%a2
	movea.l	SCREEN(%a2),%a0
	moveq	#0,%d0
	move.w	4(%a3),%d0		| wd_LeftEdge
	moveq	#0,%d4
	move.w	12(%a0),%d4		| sc_Width
	sub.l	%d2,%d4
	bpl.s	2f
	moveq	#0,%d4
2:	cmp.l	%d4,%d0
	ble.s	3f
	move.l	%d4,%d0
3:	moveq	#0,%d1
	move.w	6(%a3),%d1		| wd_TopEdge
	moveq	#0,%d4
	move.w	14(%a0),%d4		| sc_Height
	sub.l	%d3,%d4
	bpl.s	4f
	moveq	#0,%d4
4:	cmp.l	%d4,%d1
	ble.s	5f
	move.l	%d4,%d1
5:	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	%a3,%a0
	jsr	-486(%a6)		| ChangeWindowBox
	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| To the screen of its own, in the mode fullmode finds. It tells when none opens,
| and the window stays.
fullon:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	bsr.w	fullmode
	tst.l	%d0
	beq.s	fullon_no
	move.l	%d0,%d4			| the size
	bsr.w	findmode
	cmp.l	#-1,%d0
	beq.s	fullon_no
	bsr.w	openfull
	beq.s	fullon_no
	lea	vars(%pc),%a2
	move.l	%a3,WBWIN(%a2)
	movea.l	%d0,%a3
	bsr.w	draw
	bra.s	fullon_end
fullon_no:
	lea	msg_nofull(%pc),%a0
	bsr.w	report
fullon_end:
	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| Back to the window, at the size of the picture of now
fulloff:
	bsr.w	closefull
| The window again after the screen of its own closed
towindow:
	movem.l	%a2/%a6,-(%sp)
	bsr.w	fitwindow
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	%a3,%a0
	jsr	-450(%a6)		| ActivateWindow
	bsr.w	draw
	movem.l	(%sp)+,%a2/%a6
	rts

| The screen of its own again for another picture, if the mode is another now:
| with USEAUTOMODE for its size, on uae4arm when the device was turned; the
| one there stays if none opens. The new one opens
| behind the old, comes to the front drawn, and only then the old one
| closes: the Workbench is not seen in between.
fullrefit:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	bsr.w	fullmode
	move.l	%d0,%d4
	beq.s	9f
	moveq	#0,%d1			| the size of now
	move.w	8(%a3),%d1		| wd_Width
	swap	%d1
	move.w	10(%a3),%d1		| wd_Height
	cmp.l	%d1,%d4			| the same: it stays
	beq.s	9f
	move.l	%d4,%d0
	bsr.w	findmode
	cmp.l	#-1,%d0
	beq.s	9f
	lea	scrbehind(%pc),%a0
	move.l	#1,(%a0)
	bsr.w	openfull
	lea	scrbehind(%pc),%a0
	clr.l	(%a0)
	tst.l	%d0
	beq.s	9f			| none: this one stays
	lea	vars(%pc),%a2
	movea.l	%a3,%a1			| the old window
	movea.l	%d0,%a3
	movea.l	FULLSCR(%a2),%a0	| openfull has put the new screen there
	move.l	OLDSCR(%pc),-(%sp)
	move.l	%a1,-(%sp)
	bsr.w	draw
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	FULLSCR(%a2),%a0
	jsr	-252(%a6)		| ScreenToFront
	movea.l	(%sp)+,%a0
	jsr	-72(%a6)		| CloseWindow
	movea.l	(%sp)+,%a0
	jsr	-66(%a6)		| CloseScreen
9:	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| With each tick on the screen of its own: was the device uae4arm runs on
| turned? Then the mode for how it is held now, at once: until then the
| picture is seen in the mode of before. Nothing to ask anywhere else: HELD
| is 0 there.
lookturned:
	movem.l	%d6-%d7/%a2,-(%sp)
	lea	vars(%pc),%a2
	tst.l	FULLSCR(%a2)
	beq.s	9f
	tst.l	HELD(%a2)
	beq.s	9f
	movea.l	SCREEN(%a2),%a0
	moveq	#0,%d6
	move.w	12(%a0),%d6		| sc_Width
	moveq	#0,%d7
	move.w	14(%a0),%d7		| sc_Height
	bsr.w	devicesize
	tst.l	%d0
	beq.s	9f
	cmp.l	HELD(%a2),%d0
	beq.s	9f
	bsr.w	fullrefit
9:	movem.l	(%sp)+,%d6-%d7/%a2
	rts

| Closes the window and screen of its own; %a3 the one on Workbench again
closefull:
	movem.l	%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	movea.l	%a3,%a0
	jsr	-72(%a6)		| CloseWindow
	movea.l	WBWIN(%a2),%a3
	movea.l	FULLSCR(%a2),%a0
	clr.l	FULLSCR(%a2)
	jsr	-66(%a6)		| CloseScreen
	movem.l	(%sp)+,%a2/%a6
	rts

| The size of the device uae4arm shows its screen on (or of a monitor there),
| width << 16 | height, turned as it is held; 0 anywhere else. An older
| uae4arm does not tell how it is held: then upright if the Workbench, %d6 x
| %d7, is. Only where
| there is uae.resource, which an emulator puts in, are the addresses of
| uaelib looked at; uae4arm alone knows the function, others give 0.
devicesize:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	movea.l	4.w,%a6
	lea	uaeresname(%pc),%a1
	jsr	-498(%a6)		| OpenResource
	tst.l	%d0
	beq.s	devicesize_none
	movea.l	#0xF0FF60,%a2		| or $EFFF60 when the boot ROM moved for CDTV
	bsr.s	isuaelib
	beq.s	1f
	movea.l	#0xEFFF60,%a2
	bsr.s	isuaelib
	bne.s	devicesize_none
1:	moveq	#0,%d0			| the version of the host's side
	bsr.s	callhost
	cmp.l	#HV_NATIVE_VERSION,%d0
	blt.s	devicesize_none
	moveq	#HV_DEVICE,%d0
	bsr.s	callhost
	tst.l	%d0
	bne.s	devicesize_end
	moveq	#HV_NATIVE,%d0
	bsr.s	callhost
	cmp.l	%d6,%d7
	bls.s	devicesize_end
	swap	%d0
	bra.s	devicesize_end
devicesize_none:
	moveq	#0,%d0
devicesize_end:
	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| Calls uaelib at %a2: %d0 the command, no arguments; %d0 the result
callhost:
	clr.l	-(%sp)
	clr.l	-(%sp)
	clr.l	-(%sp)
	clr.l	-(%sp)
	move.l	%d0,-(%sp)
	move.l	#HOSTVIDEO,-(%sp)
	jsr	(%a2)
	lea	24(%sp),%sp
	rts

| Z set if %a2 points at a trap followed by RTS
isuaelib:
	move.w	(%a2),%d0
	and.w	#0xF000,%d0
	cmp.w	#0xA000,%d0
	bne.s	1f
	cmp.w	#0x4E75,2(%a2)
1:	rts

| The size of the screen of its own, width << 16 | height: of the RTG modes
| of the Workbench's proportions - on uae4arm of the device's, no larger than
| it shows whole, if there are any - the largest, or with USEAUTOMODE the
| smallest that holds the picture, else the largest; the Workbench's own
| size when there is none.
fullmode:
	movem.l	%d2-%d7/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	movea.l	SCREEN(%a2),%a0
	moveq	#0,%d6
	move.w	12(%a0),%d6		| sc_Width
	moveq	#0,%d7
	move.w	14(%a0),%d7		| sc_Height
	bsr.w	devicesize
	move.l	%d0,HELD(%a2)
	move.l	%d0,DEVICE(%a2)
	beq.s	fullmode_scan
	moveq	#0,%d7
	move.w	%d0,%d7
	swap	%d0
	moveq	#0,%d6
	move.w	%d0,%d6
fullmode_scan:
	movea.l	GFXBASE(%a2),%a6
	moveq	#-1,%d2			| INVALID_ID: from the first
	moveq	#0,%d4			| the smallest that holds it
	moveq	#0,%d5			| the largest
1:	move.l	%d2,%d0
	jsr	-732(%a6)		| NextDisplayInfo
	move.l	%d0,%d2
	cmp.l	#-1,%d0
	beq.w	3f
	suba.l	%a0,%a0
	lea	diminfo(%pc),%a1
	moveq	#88,%d0			| sizeof(struct DimensionInfo)
	move.l	#0x80001000,%d1		| DTAG_DIMS
	jsr	-756(%a6)		| GetDisplayInfoData
	tst.l	%d0
	beq.s	1b
	lea	diminfo(%pc),%a0
	cmp.w	#15,16(%a0)		| dim_MaxDepth: RTG only
	bcs.s	1b
	moveq	#0,%d0
	move.w	30(%a0),%d0		| Nominal.MaxX
	sub.w	26(%a0),%d0
	addq.l	#1,%d0			| the width
	moveq	#0,%d1
	move.w	32(%a0),%d1		| Nominal.MaxY
	sub.w	28(%a0),%d1
	addq.l	#1,%d1			| the height
	tst.l	DEVICE(%a2)
	beq.s	7f
	moveq	#15,%d3			| larger than the device: only shrunk;
	add.l	%d6,%d3			| its own size comes rounded to 16
	cmp.l	%d3,%d0
	bhi.w	1b
	moveq	#15,%d3
	add.l	%d7,%d3
	cmp.l	%d3,%d1
	bhi.w	1b
7:
| the proportions asked for, within 2 per cent: a width comes rounded to 16
	move.l	%d0,%d3
	mulu.l	%d7,%d3			| w * wbh
	movea.l	%d1,%a1			| the height, kept
	mulu.l	%d6,%d1			| h * wbw
	sub.l	%d1,%d3
	bpl.s	2f
	neg.l	%d3
2:	mulu.l	#50,%d3
	cmp.l	%d1,%d3
	bhi.w	1b
	move.l	%a1,%d1
	move.l	%d0,%d3			| width << 16 | height
	swap	%d3
	move.w	%d1,%d3
	cmp.l	%d5,%d3			| the largest: by width
	bls.s	4f
	move.l	%d3,%d5
4:	cmp.l	PICW(%a2),%d0		| holds the picture?
	bcs.w	1b
	cmp.l	PICH(%a2),%d1
	bcs.w	1b
	tst.l	%d4
	beq.s	5f
	cmp.l	%d4,%d3			| the smallest
	bcc.w	1b
5:	move.l	%d3,%d4
	bra.w	1b
3:	move.l	%d5,%d0			| the largest
	tst.l	AUTOMODE(%a2)
	beq.s	6f
	tst.l	%d4			| USEAUTOMODE: the one that holds it
	beq.s	6f
	move.l	%d4,%d0
6:	tst.l	%d0
	bne.s	fullmode_end
	tst.l	DEVICE(%a2)
	beq.s	7f
	clr.l	DEVICE(%a2)		| none of the device's: the Workbench's
	movea.l	SCREEN(%a2),%a0
	moveq	#0,%d6
	move.w	12(%a0),%d6
	moveq	#0,%d7
	move.w	14(%a0),%d7
	bra.w	fullmode_scan
7:	move.l	%d6,%d0			| none: the Workbench's own size
	swap	%d0
	move.w	%d7,%d0
fullmode_end:
	movem.l	(%sp)+,%d2-%d7/%a2/%a6
	rts

| The mode of the size %d0 (width << 16 | height), of the most bits above 8
| it comes in. Names come from the display database, so it needs nothing of
| Picasso96. %d0 the ModeID or -1, %d1 its depth.
findmode:
	movem.l	%d2-%d5/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	movea.l	GFXBASE(%a2),%a6
	move.l	%d0,%d4			| the size
	moveq	#-1,%d2			| INVALID_ID: from the first
	moveq	#-1,%d3			| the best yet
	moveq	#0,%d5			| its depth
1:	move.l	%d2,%d0
	jsr	-732(%a6)		| NextDisplayInfo
	move.l	%d0,%d2
	cmp.l	#-1,%d0
	beq.s	2f
	suba.l	%a0,%a0
	lea	diminfo(%pc),%a1
	moveq	#88,%d0			| sizeof(struct DimensionInfo)
	move.l	#0x80001000,%d1		| DTAG_DIMS
	jsr	-756(%a6)		| GetDisplayInfoData
	tst.l	%d0
	beq.s	1b
	lea	diminfo(%pc),%a0
	moveq	#0,%d0
	move.w	16(%a0),%d0		| dim_MaxDepth
	cmp.l	#15,%d0
	bcs.s	1b
	cmp.l	%d5,%d0
	bls.s	1b
	move.w	30(%a0),%d1		| Nominal.MaxX
	sub.w	26(%a0),%d1
	addq.w	#1,%d1
	swap	%d1
	move.w	32(%a0),%d1		| Nominal.MaxY
	sub.w	28(%a0),%d1
	addq.w	#1,%d1
	cmp.l	%d4,%d1
	bne.s	1b
	move.l	%d2,%d3
	move.l	%d0,%d5
	bra.s	1b
2:	move.l	%d3,%d0
	move.l	%d5,%d1
	movem.l	(%sp)+,%d2-%d5/%a2/%a6
	rts

| A screen of the mode %d0 of depth %d1 and the size %d4, with a window over
| all of it. %d0: the window, or 0 with Z set; FULLSCR has the screen, and
| OLDSCR the one that was there.
openfull:
	movem.l	%d2-%d3/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	moveq	#0,%d2
	move.w	%d4,%d2			| height
	move.l	%d4,%d3
	clr.w	%d3
	swap	%d3			| width
	lea	fullscrtags(%pc),%a1
	move.l	%d0,4(%a1)		| SA_DisplayID
	move.l	%d3,12(%a1)		| SA_Width
	move.l	%d2,20(%a1)		| SA_Height
	move.l	%d1,28(%a1)		| SA_Depth
	suba.l	%a0,%a0
	jsr	-612(%a6)		| OpenScreenTagList
	tst.l	%d0
	beq.s	1f
	lea	OLDSCR(%pc),%a0
	move.l	FULLSCR(%a2),(%a0)
	move.l	%d0,FULLSCR(%a2)
	lea	fullwintags(%pc),%a1
	move.l	%d3,4(%a1)		| WA_Width
	move.l	%d2,12(%a1)		| WA_Height
	move.l	%d0,20(%a1)		| WA_CustomScreen
	suba.l	%a0,%a0
	jsr	-606(%a6)		| OpenWindowTagList
	tst.l	%d0
	bne.s	1f
	movea.l	FULLSCR(%a2),%a0
	move.l	OLDSCR(%pc),FULLSCR(%a2)
	jsr	-66(%a6)		| CloseScreen
	moveq	#0,%d0
1:	movem.l	(%sp)+,%d2-%d3/%a2/%a6
	tst.l	%d0
	rts

| Z set if the name at %a1 is the word at %a0 (in capitals), in any case
isword:
	move.l	%a1,-(%sp)
1:	move.b	(%a1)+,%d0
	cmp.b	#'a',%d0
	bcs.s	2f
	cmp.b	#'z',%d0
	bhi.s	2f
	sub.b	#32,%d0
2:	cmp.b	(%a0)+,%d0
	bne.s	3f
	tst.b	%d0
	bne.s	1b
3:	movea.l	(%sp)+,%a1
	rts

| The next picture of the drawer by name with %d0 1, or the one before with
| -1; past the last the first again. Nothing when the picture is the only
| one; one the datatypes cannot read is told, and the one shown stays.
nextfile:
	movem.l	%d2-%d4/%d6-%d7/%a2/%a6,-(%sp)
	move.l	%d0,%d7			| the way
	lea	vars(%pc),%a2
	movea.l	%a5,%a6
	lea	pattern(%pc),%a0
	move.l	%a0,%d1
	lea	patbuf(%pc),%a0
	move.l	%a0,%d2
	move.l	#PATBUFSIZE,%d3
	jsr	-966(%a6)		| ParsePatternNoCase
	tst.l	%d0
	bmi.w	next_end
| The picture shown: its name as the drawer has it, and the drawer
	move.l	NAME(%a2),%d1
	moveq	#-2,%d2			| ACCESS_READ
	jsr	-84(%a6)		| Lock
	move.l	%d0,%d4
	beq.w	next_end
	move.l	%d4,%d1
	lea	fib(%pc),%a0
	move.l	%a0,%d2
	jsr	-102(%a6)		| Examine
	lea	curname(%pc),%a1
	clr.b	(%a1)
	tst.l	%d0
	beq.s	1f
	lea	fib+8(%pc),%a0		| fib_FileName
	bsr.w	copyname
1:	move.l	%d4,%d1
	jsr	-210(%a6)		| ParentDir
	move.l	%d0,%d6			| the drawer
	move.l	%d4,%d1
	jsr	-90(%a6)		| UnLock
	tst.l	%d6
	beq.w	next_end
	lea	bestname(%pc),%a0
	clr.b	(%a0)
	lea	endname(%pc),%a0
	clr.b	(%a0)
	move.l	%d6,%d1
	lea	fib(%pc),%a0
	move.l	%a0,%d2
	jsr	-102(%a6)		| Examine: the drawer itself
	tst.l	%d0
	beq.w	next_unlock
| Through the drawer: of the pictures, the nearest after the one shown the
| way it goes, and the first that way, for past the end
next_loop:
	move.l	%d6,%d1
	lea	fib(%pc),%a0
	move.l	%a0,%d2
	jsr	-108(%a6)		| ExNext
	tst.l	%d0
	beq.s	next_done
	lea	fib(%pc),%a0
	tst.l	4(%a0)			| fib_DirEntryType: above 0 for drawers
	bgt.s	next_loop
	lea	patbuf(%pc),%a0
	move.l	%a0,%d1
	lea	fib+8(%pc),%a0
	move.l	%a0,%d2
	jsr	-972(%a6)		| MatchPatternNoCase
	tst.l	%d0
	beq.s	next_loop
	lea	fib+8(%pc),%a0
	lea	curname(%pc),%a1
	bsr.w	cmpname
	ble.s	3f			| not after the one shown
	lea	bestname(%pc),%a1
	tst.b	(%a1)
	beq.s	2f
	lea	fib+8(%pc),%a0
	bsr.w	cmpname
	bge.s	3f			| not nearer
2:	lea	fib+8(%pc),%a0
	lea	bestname(%pc),%a1
	bsr.w	copyname
3:	lea	endname(%pc),%a1
	tst.b	(%a1)
	beq.s	4f
	lea	fib+8(%pc),%a0
	bsr.w	cmpname
	bge.s	next_loop
4:	lea	fib+8(%pc),%a0
	lea	endname(%pc),%a1
	bsr.w	copyname
	bra.s	next_loop
next_done:
	lea	bestname(%pc),%a0
	tst.b	(%a0)
	bne.s	5f
	lea	endname(%pc),%a0	| past the end: from the other end
	tst.b	(%a0)
	beq.s	next_unlock
	lea	curname(%pc),%a1
	bsr.w	cmpname
	beq.s	next_unlock		| the only picture
	lea	endname(%pc),%a0
| Its path: the drawer's, and the name added
5:	move.l	%a0,-(%sp)
	move.l	%d6,%d1
	lea	pathbuf(%pc),%a0
	move.l	%a0,%d2
	move.l	#PATHSIZE,%d3
	jsr	-402(%a6)		| NameFromLock
	move.l	(%sp)+,%d2
	tst.l	%d0
	beq.s	next_unlock
	lea	pathbuf(%pc),%a0
	move.l	%a0,%d1
	move.l	#PATHSIZE,%d3
	jsr	-882(%a6)		| AddPart
	tst.l	%d0
	beq.s	next_unlock
	move.l	%d6,%d1
	jsr	-90(%a6)		| UnLock
	lea	pathbuf(%pc),%a0
	move.l	%a0,NAME(%a2)
	bsr.w	setdrawer
	movem.l	(%sp)+,%d2-%d4/%d6-%d7/%a2/%a6
	bra.w	opennew			| with %d6 the WBStartup message again
next_unlock:
	move.l	%d6,%d1
	movea.l	%a5,%a6
	jsr	-90(%a6)		| UnLock
next_end:
	movem.l	(%sp)+,%d2-%d4/%d6-%d7/%a2/%a6
	rts

| Compares the names at %a0 and %a1, letters in either case alike: %d0 and
| the flags above 0 when the first comes after the second the way %d7 goes,
| below 0 before, 0 when they are the same
cmpname:
	movem.l	%d1/%a0-%a1,-(%sp)
1:	move.b	(%a0)+,%d0
	cmp.b	#'A',%d0
	bcs.s	2f
	cmp.b	#'Z',%d0
	bhi.s	2f
	add.b	#32,%d0
2:	move.b	(%a1)+,%d1
	cmp.b	#'A',%d1
	bcs.s	3f
	cmp.b	#'Z',%d1
	bhi.s	3f
	add.b	#32,%d1
3:	cmp.b	%d1,%d0
	bne.s	4f
	tst.b	%d0
	bne.s	1b
	moveq	#0,%d0
	bra.s	6f
4:	bhi.s	5f
	moveq	#-1,%d0
	bra.s	7f
5:	moveq	#1,%d0
7:	tst.l	%d7
	bpl.s	6f
	neg.l	%d0
6:	movem.l	(%sp)+,%d1/%a0-%a1
	tst.l	%d0
	rts

| Copies the name at %a0 to %a1, as much as a FileInfoBlock holds
copyname:
	moveq	#106,%d0
1:	move.b	(%a0)+,(%a1)+
	dbeq	%d0,1b
	clr.b	-1(%a1)
	rts

| The picture's size, made to fit the screen in the same shape: %d1 width,
| %d2 height
fitsize:
	movem.l	%d3-%d4/%a2,-(%sp)
	lea	vars(%pc),%a2
	move.l	PICW(%a2),%d1
	move.l	PICH(%a2),%d2
	movea.l	SCREEN(%a2),%a0
	moveq	#0,%d3
	move.w	12(%a0),%d3		| sc_Width
	moveq	#0,%d4
	move.w	14(%a0),%d4		| sc_Height
	sub.l	#32,%d3			| room for the borders
	sub.l	#64,%d4			| and the screen's title bar
	cmp.l	%d3,%d1
	bls.s	1f
	mulu.l	%d3,%d2
	divu.l	%d1,%d2
	move.l	%d3,%d1
1:	cmp.l	%d4,%d2
	bls.s	2f
	mulu.l	%d4,%d1
	divu.l	%d2,%d1
	move.l	%d4,%d2
2:	movem.l	(%sp)+,%d3-%d4/%a2
	rts

| Copies the name at %a0, NULL for none, to the DTNAMESIZE bytes at %a1
copydtname:
	clr.b	(%a1)
	move.l	%a0,%d0
	beq.s	2f
	moveq	#DTNAMESIZE-2,%d0
1:	move.b	(%a0)+,(%a1)+
	dbeq	%d0,1b
	clr.b	-(%a1)
2:	rts

| The title: the file's name, the picture's size and the name of the datatype
| that read it, in titlebuf
maketitle:
	movem.l	%d2/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	move.l	NAME(%a2),%d1
	movea.l	%a5,%a6
	jsr	-870(%a6)		| FilePart
	movea.l	%d0,%a1
	lea	titlebuf(%pc),%a0
	move.w	#TITLESIZE-32-DTNAMESIZE-1,%d0
1:	move.b	(%a1)+,(%a0)+
	dbeq	%d0,1b
	move.b	#' ',-1(%a0)
	move.b	#'(',(%a0)+
	move.l	PICW(%a2),%d0
	bsr.s	putdec
	move.b	#'x',(%a0)+
	move.l	PICH(%a2),%d0
	bsr.s	putdec
	move.b	#')',(%a0)+
	lea	picdtname(%pc),%a1
	tst.b	(%a1)
	beq.s	3f
	move.b	#' ',(%a0)+
	move.b	#'(',(%a0)+
2:	move.b	(%a1)+,(%a0)+
	bne.s	2b
	move.b	#')',-1(%a0)
3:	clr.b	(%a0)
	movem.l	(%sp)+,%d2/%a2/%a6
	rts

| Writes %d0 in decimal at %a0 on
putdec:
	move.l	%d2,-(%sp)
	moveq	#0,%d2			| digits
1:	divul.l	#10,%d1:%d0		| %d0 the rest, %d1 the digit
	add.b	#'0',%d1
	move.b	%d1,-(%sp)
	addq.l	#1,%d2
	tst.l	%d0
	bne.s	1b
2:	move.b	(%sp)+,(%a0)+
	subq.l	#1,%d2
	bne.s	2b
	move.l	(%sp)+,%d2
	rts

| What the window's screen is: %d0 1 RTG with 16 or 32 bits, -1 RTG with
| fewer, 0 no RTG
screenformat:
	movem.l	%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	movea.l	P96BASE(%a2),%a6
	movea.l	SCREEN(%a2),%a0
	movea.l	88(%a0),%a0		| sc_RastPort.rp_BitMap (84 + 4)
	move.l	%a0,-(%sp)
	moveq	#P96BMA_ISP96,%d0
	jsr	-42(%a6)		| p96GetBitMapAttr
	movea.l	(%sp)+,%a0
	tst.l	%d0
	beq.s	1f
	moveq	#P96BMA_BYTESPERPIXEL,%d0
	jsr	-42(%a6)		| p96GetBitMapAttr
	cmp.l	#2,%d0
	scc	%d0
	extb.l	%d0
	neg.l	%d0			| 1 with two bytes or more, else 0
	bne.s	1f
	moveq	#-1,%d0
1:	movem.l	(%sp)+,%a2/%a6
	rts

| The images and gadgets of the bottom border, linked in the order of the
| vars, on the screen in SCREEN with its DrawInfo; and the button of the
| title bar. %d0: 0 when one did not come.
makegadgets:
	movem.l	%d2-%d4/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	movea.l	INTUITIONBASE(%a2),%a6
	moveq	#1,%d2			| SYSISIZE_LOWRES
	movea.l	SCREEN(%a2),%a0
	btst	#1,20(%a0)		| sc_Flags & SCREENHIRES (0x200)
	beq.s	1f
	moveq	#0,%d2			| SYSISIZE_MEDRES
1:	lea	imagetags(%pc),%a0
	move.l	DRAWINFO(%a2),4(%a0)	| SYSIA_DrawInfo
	move.l	%d2,12(%a0)		| SYSIA_Size
	moveq	#2,%d0			| SIZEIMAGE
	bsr.w	newimage
	move.l	%d0,IMGSIZE(%a2)
	beq.w	makegadgets_end
	move.l	#IA_Width,%d0
	bsr.w	getattr
	move.l	%d0,SIZEW(%a2)
	move.l	#IA_Height,%d0
	movea.l	IMGSIZE(%a2),%a0
	bsr.w	getattr
	move.l	%d0,SIZEH(%a2)
	moveq	#0x0C,%d0		| RIGHTIMAGE: the picture after
	bsr.w	newimage
	move.l	%d0,IMGNEXT(%a2)
	beq.w	makegadgets_end
	move.l	#IA_Width,%d0
	bsr.w	getattr
	move.l	%d0,NEXTW(%a2)
	moveq	#0x0A,%d0		| LEFTIMAGE: the picture before
	bsr.w	newimage
	move.l	%d0,IMGPREV(%a2)
	beq.w	makegadgets_end
	move.l	#IA_Width,%d0
	bsr.w	getattr
	move.l	%d0,PREVW(%a2)
	moveq	#0x0B,%d0		| UPIMAGE: another file
	bsr.w	newimage
	move.l	%d0,IMGOPEN(%a2)
	beq.w	makegadgets_end
	move.l	#IA_Width,%d0
	bsr.w	getattr
	move.l	%d0,OPENW(%a2)
| The button for the screen of its own: in the title bar, left of the zoom
| gadget, as one more of the system's; a list of its own, put before the
| window's gadgets once it is open, or the drag bar would take its clicks
	moveq	#0,%d0			| DEPTHIMAGE
	bsr.w	newimage
	beq.w	makegadgets_end
	bsr.w	widthgone
	move.l	%d0,%d3
	moveq	#1,%d0			| ZOOMIMAGE
	bsr.w	newimage
	beq.w	makegadgets_end
	bsr.w	widthgone
	add.l	%d0,%d3			| the two gadgets overlap by a pixel
	subq.l	#1,%d3
	move.l	GFXBASE(%a2),%d0
	bsr.w	makefullclass
	move.l	%d0,FULLCLASS(%a2)
	beq.w	makegadgets_end
	lea	imagetags(%pc),%a1
	move.l	#1,20(%a1)		| SYSIA_Which: ZOOMIMAGE
	movea.l	%d0,%a0
	bsr.w	newfullimage
	move.l	%d0,IMGFULL(%a2)
	beq.w	makegadgets_end
	movea.l	%d0,%a0
	move.l	#IA_Width,%d0
	bsr.w	getattr
	move.l	%d0,FULLW(%a2)
	add.l	%d0,%d3			| and this one with them
	subq.l	#1,%d3
	lea	titletags(%pc),%a1
	neg.l	%d3
	move.l	%d3,4(%a1)		| GA_RelRight
	move.l	IMGFULL(%a2),12(%a1)	| GA_Image
	lea	buttonclass(%pc),%a0
	bsr.w	newobject
	move.l	%d0,GADFULL(%a2)
	beq.w	makegadgets_end
| The buttons, left of the size gadget: back, on, another file
	lea	buttontags(%pc),%a0
	moveq	#1,%d1
	sub.l	SIZEH(%a2),%d1
	move.l	%d1,12(%a0)		| GA_RelBottom
	move.l	SIZEW(%a2),%d0
	add.l	OPENW(%a2),%d0
	add.l	NEXTW(%a2),%d0
	add.l	PREVW(%a2),%d0
	moveq	#1,%d1
	sub.l	%d0,%d1
	move.l	%d1,4(%a0)		| GA_RelRight
	move.l	IMGPREV(%a2),20(%a0)	| GA_Image
	move.l	#GAD_PREV,28(%a0)	| GA_ID
	clr.l	36(%a0)			| GA_Previous: the first
	movea.l	%a0,%a1
	lea	buttonclass(%pc),%a0
	bsr.w	newobject
	move.l	%d0,GADPREV(%a2)
	beq.w	makegadgets_end
	lea	buttontags(%pc),%a0
	move.l	SIZEW(%a2),%d0
	add.l	OPENW(%a2),%d0
	add.l	NEXTW(%a2),%d0
	moveq	#1,%d1
	sub.l	%d0,%d1
	move.l	%d1,4(%a0)		| GA_RelRight
	move.l	IMGNEXT(%a2),20(%a0)	| GA_Image
	move.l	#GAD_NEXT,28(%a0)	| GA_ID
	move.l	GADPREV(%a2),36(%a0)	| GA_Previous
	movea.l	%a0,%a1
	lea	buttonclass(%pc),%a0
	bsr.w	newobject
	move.l	%d0,GADNEXT(%a2)
	beq.w	makegadgets_end
	lea	buttontags(%pc),%a0
	move.l	SIZEW(%a2),%d0
	add.l	OPENW(%a2),%d0
	moveq	#1,%d1
	sub.l	%d0,%d1
	move.l	%d1,4(%a0)		| GA_RelRight
	move.l	IMGOPEN(%a2),20(%a0)	| GA_Image
	move.l	#GAD_OPEN,28(%a0)	| GA_ID
	move.l	GADNEXT(%a2),36(%a0)	| GA_Previous
	movea.l	%a0,%a1
	lea	buttonclass(%pc),%a0
	bsr.w	newobject
	move.l	%d0,GADOPEN(%a2)
makegadgets_end:
	movem.l	(%sp)+,%d2-%d4/%a2/%a6
	rts

| A sysiclass image of the kind in %d0, with imagetags; in %d0 and %a0.
| Needs INTUITIONBASE in %a6.
newimage:
	lea	imagetags(%pc),%a1
	move.l	%d0,20(%a1)		| SYSIA_Which
	lea	sysiclass(%pc),%a0
| An object of the class named at %a0, with the tags at %a1
newobject:
	move.l	%a2,-(%sp)
	movea.l	%a1,%a2
	movea.l	%a0,%a1
	suba.l	%a0,%a0
	jsr	-636(%a6)		| NewObjectA
	movea.l	%d0,%a0
	movea.l	(%sp)+,%a2
	tst.l	%d0
	rts

| The attribute %d0 of the object %a0, with INTUITIONBASE in %a6
getattr:
	move.l	%a2,-(%sp)
	lea	vars(%pc),%a2
	lea	STORE(%a2),%a1
	clr.l	(%a1)
	jsr	-654(%a6)		| GetAttr
	move.l	STORE(%a2),%d0
	movea.l	(%sp)+,%a2
	rts

| The width of the image %a0, which is disposed of; in %d0
widthgone:
	move.l	%a0,-(%sp)
	move.l	#IA_Width,%d0
	bsr.w	getattr
	movea.l	(%sp)+,%a0
	move.l	%d0,-(%sp)
	jsr	-642(%a6)		| DisposeObject
	move.l	(%sp)+,%d0
	rts

| Draws the picture into the inside of the window %a3: scaled to fit it in
| its shape, in the middle, black around it
draw:
	movem.l	%d2-%d7/%a2/%a6,-(%sp)
	lea	vars(%pc),%a2
	tst.l	PIXELS(%a2)
	beq.w	draw_end
| The inside of the window: %d6 x %d7 at its borders
	moveq	#0,%d0
	moveq	#0,%d6
	move.w	8(%a3),%d6		| wd_Width
	move.b	54(%a3),%d0		| wd_BorderLeft
	sub.l	%d0,%d6
	move.b	56(%a3),%d0		| wd_BorderRight
	sub.l	%d0,%d6
	moveq	#0,%d7
	move.w	10(%a3),%d7		| wd_Height
	move.b	55(%a3),%d0		| wd_BorderTop
	sub.l	%d0,%d7
	move.b	57(%a3),%d0		| wd_BorderBottom
	sub.l	%d0,%d7
	tst.l	%d6
	ble.w	draw_end
	tst.l	%d7
	ble.w	draw_end
| The size it is shown at: %d4 x %d5
	move.l	PICW(%a2),%d0
	mulu.l	%d7,%d0			| picw * h
	move.l	PICH(%a2),%d1
	mulu.l	%d6,%d1			| pich * w
	cmp.l	%d1,%d0
	bhi.s	1f
	move.l	%d7,%d5			| as high as the window
	move.l	PICW(%a2),%d4
	mulu.l	%d7,%d4
	divu.l	PICH(%a2),%d4
	bra.s	2f
1:	move.l	%d6,%d4			| as wide
	move.l	PICH(%a2),%d5
	mulu.l	%d6,%d5
	divu.l	PICW(%a2),%d5
2:	tst.l	%d4
	bne.s	3f
	moveq	#1,%d4
3:	tst.l	%d5
	bne.s	3f
	moveq	#1,%d5
3:	dbg	"scale"
	bsr.w	scale
	dbg	"scaled"
	tst.l	%d0
	beq.w	draw_end		| no memory: nothing drawn
| Where: %d2, %d3 in the window
	moveq	#0,%d2
	move.b	54(%a3),%d2		| wd_BorderLeft
	move.l	%d6,%d0
	sub.l	%d4,%d0
	lsr.l	#1,%d0
	add.l	%d0,%d2
	moveq	#0,%d3
	move.b	55(%a3),%d3		| wd_BorderTop
	move.l	%d7,%d0
	sub.l	%d5,%d0
	lsr.l	#1,%d0
	add.l	%d0,%d3
	movea.l	P96BASE(%a2),%a6
	lea	renderinfo(%pc),%a0
	move.l	SCALED(%a2),(%a0)	| ri_Memory
	move.l	%d4,%d0
	lsl.l	#2,%d0
	move.w	%d0,4(%a0)		| ri_BytesPerRow
	move.l	#RGBFB_A8R8G8B8,8(%a0)	| ri_RGBFormat
	moveq	#0,%d0
	moveq	#0,%d1
	movea.l	50(%a3),%a1		| wd_RPort
	jsr	-102(%a6)		| p96WritePixelArray
| Black around it, the inside's corner first: 0 x0, 4 y0, 8 the picture's
| x, 12 its y, 16 its width, 20 its height
	moveq	#0,%d0
	move.b	54(%a3),%d0		| wd_BorderLeft
	moveq	#0,%d1
	move.b	55(%a3),%d1		| wd_BorderTop
	movem.l	%d0-%d5,-(%sp)
	move.l	(%sp),%d0		| above
	move.l	4(%sp),%d1
	move.l	%d0,%d2
	add.l	%d6,%d2
	subq.l	#1,%d2
	move.l	12(%sp),%d3
	subq.l	#1,%d3
	bsr.w	black
	move.l	(%sp),%d0		| below
	move.l	12(%sp),%d1
	add.l	20(%sp),%d1
	move.l	%d0,%d2
	add.l	%d6,%d2
	subq.l	#1,%d2
	move.l	4(%sp),%d3
	add.l	%d7,%d3
	subq.l	#1,%d3
	bsr.w	black
	move.l	(%sp),%d0		| left
	move.l	12(%sp),%d1
	move.l	8(%sp),%d2
	subq.l	#1,%d2
	move.l	%d1,%d3
	add.l	20(%sp),%d3
	subq.l	#1,%d3
	bsr.w	black
	move.l	8(%sp),%d0		| right
	add.l	16(%sp),%d0
	move.l	12(%sp),%d1
	move.l	(%sp),%d2
	add.l	%d6,%d2
	subq.l	#1,%d2
	move.l	%d1,%d3
	add.l	20(%sp),%d3
	subq.l	#1,%d3
	bsr.w	black
	lea	24(%sp),%sp
draw_end:
	movem.l	(%sp)+,%d2-%d7/%a2/%a6
	rts

| Black from %d0, %d1 to %d2, %d3 in the window, when that is a box
black:
	cmp.l	%d0,%d2
	blt.s	1f
	cmp.l	%d1,%d3
	blt.s	1f
	movem.l	%d4/%a6,-(%sp)
	lea	vars(%pc),%a0
	movea.l	P96BASE(%a0),%a6
	movea.l	50(%a3),%a1		| wd_RPort
	moveq	#0,%d4			| ARGB black
	jsr	-126(%a6)		| p96RectFill
	movem.l	(%sp)+,%d4/%a6
1:	rts

| The picture scaled to %d4 x %d5 into SCALED, nearest pixel: first the
| offset in the picture's row of each column, after the pixels, then the
| rows. %d0: 0 when there is no memory for it.
scale:
	movem.l	%d2-%d7/%a2-%a4/%a6,-(%sp)
	lea	vars(%pc),%a2
	move.l	%d4,%d0
	mulu.l	%d5,%d0
	add.l	%d4,%d0			| pixels, and the offsets
	lsl.l	#2,%d0
	cmp.l	SCALEDSIZE(%a2),%d0
	bls.s	2f
| A larger buffer
	move.l	%d0,%d2
	movea.l	4,%a6
	move.l	SCALED(%a2),%d0
	beq.s	1f
	movea.l	%d0,%a1
	jsr	-690(%a6)		| FreeVec
	clr.l	SCALED(%a2)
	clr.l	SCALEDSIZE(%a2)
1:	move.l	%d2,%d0
	moveq	#0,%d1			| MEMF_ANY
	jsr	-684(%a6)		| AllocVec
	move.l	%d0,SCALED(%a2)
	beq.w	scale_end
	move.l	%d2,SCALEDSIZE(%a2)
| The columns: 16.16 steps through the row
2:	movea.l	SCALED(%a2),%a0
	move.l	%d4,%d0
	mulu.l	%d5,%d0
	lea	(%a0,%d0.l*4),%a4	| the offsets
	move.l	PICW(%a2),%d0
	swap	%d0
	clr.w	%d0			| picw << 16
	divu.l	%d4,%d0			| the step
	move.l	%d0,%d1
	lsr.l	#1,%d1			| from the middle of the first
	movea.l	%a4,%a1
	move.l	%d4,%d2
	subq.l	#1,%d2
3:	move.l	%d1,%d3
	clr.w	%d3
	swap	%d3
	lsl.l	#2,%d3
	move.l	%d3,(%a1)+
	add.l	%d0,%d1
	subq.l	#1,%d2
	bpl.s	3b
| The rows
	move.l	PICH(%a2),%d6
	swap	%d6
	clr.w	%d6
	divu.l	%d5,%d6			| the step down
	move.l	%d6,%d7
	lsr.l	#1,%d7			| from the middle of the first
	move.l	PICW(%a2),%d3
	lsl.l	#2,%d3			| bytes in the picture's row
	movea.l	PIXELS(%a2),%a3
	move.l	%d5,%d2
	subq.l	#1,%d2
4:	move.l	%d7,%d0
	clr.w	%d0
	swap	%d0
	mulu.l	%d3,%d0
	lea	(%a3,%d0.l),%a1		| the row it comes from
	movea.l	%a4,%a2
	move.l	%d4,%d1
	subq.l	#1,%d1
5:	move.l	(%a2)+,%d0
	move.l	(%a1,%d0.l),(%a0)+
	subq.l	#1,%d1
	bpl.s	5b
	add.l	%d6,%d7
	subq.l	#1,%d2
	bpl.s	4b
	moveq	#1,%d0
scale_end:
	movem.l	(%sp)+,%d2-%d7/%a2-%a4/%a6
	rts

| Tells the message at %a0: in the Shell after the tool's name, or in a
| requester from Workbench
report:
	tst.l	%d6
	bne.s	reportraw
| The message at %a0 to the output, after the tool's name
printmsg:
	move.l	%a0,-(%sp)
	lea	title(%pc),%a0
	bsr.s	print
	lea	colon(%pc),%a0
	bsr.s	print
	movea.l	(%sp)+,%a0
	bra.s	print
| The same without the name: the usage
reportraw:
	tst.l	%d6
	beq.s	print
	movem.l	%d2/%a2-%a3/%a6,-(%sp)
	move.l	%a0,%d2
	lea	vars(%pc),%a1
	move.l	INTUITIONBASE(%a1),%d0
	beq.s	report_end
	movea.l	%d0,%a6
	lea	easy(%pc),%a1
	move.l	#20,(%a1)		| es_StructSize
	clr.l	4(%a1)			| es_Flags
	lea	title(%pc),%a0
	move.l	%a0,8(%a1)		| es_Title
	move.l	%d2,12(%a1)		| es_TextFormat
	lea	okgadget(%pc),%a0
	move.l	%a0,16(%a1)		| es_GadgetFormat
	movea.l	%a3,%a0			| our window, if it is open
	suba.l	%a2,%a2
	suba.l	%a3,%a3
	jsr	-588(%a6)		| EasyRequestArgs
report_end:
	movem.l	(%sp)+,%d2/%a2-%a3/%a6
	rts

| Writes the string at %a0 to the output
print:
	movem.l	%d2-%d3/%a6,-(%sp)
	move.l	%a0,%d2
	moveq	#-1,%d3
print_len:
	addq.l	#1,%d3
	tst.b	(%a0)+
	bne.s	print_len
	movea.l	%a5,%a6
	jsr	-60(%a6)		| Output
	move.l	%d0,%d1
	beq.s	print_end
	jsr	-48(%a6)		| Write
print_end:
	movem.l	(%sp)+,%d2-%d3/%a6
	rts

	.include "fullimage.s"

	.even
vars:		.space	VARSIZE
OLDSCR:		.long	0		| openfull: the screen of its own before
zoombox:	.word	0, 0, 0, 0	| struct IBox
renderinfo:	.long	0		| ri_Memory
		.word	0, 0		| ri_BytesPerRow, pad
		.long	0		| ri_RGBFormat
easy:		.long	0, 0, 0, 0, 0	| struct EasyStruct
dttags:		.long	PDTA_DestMode, PMODE_V43
		.long	PDTA_Remap, 0
		.long	0
bmhtags:	.long	PDTA_BitMapHeader, 0
		.long	0
layoutmsg:	.long	DTM_PROCLAYOUT, 0, 1	| struct gpLayout: no GadgetInfo, initial
pixelmsg:	.long	PDTM_READPIXELARRAY	| struct pdtBlitPixelArray
		.long	0		| pbpa_PixelData
		.long	PBPAFMT_ARGB	| pbpa_PixelFormat
		.long	0		| pbpa_PixelArrayMod
		.long	0, 0		| pbpa_Left, pbpa_Top
		.long	0, 0		| pbpa_Width, pbpa_Height
asltags:	.long	0x80080001, 0	| ASLFR_TitleText
		.long	0x80080032, 1	| ASLFR_DoPatterns
		.long	0x8008000A, 0	| ASLFR_InitialPattern
		.long	0x8008003C, 1	| ASLFR_RejectIcons
		.long	0x80080002, 0	| ASLFR_Window
		.long	0x80080009, 0	| ASLFR_InitialDrawer
		.long	0		| TAG_DONE
wintags:	.long	0x80000076, 0	| WA_InnerWidth
		.long	0x80000077, 0	| WA_InnerHeight
		.long	0x8000006E, 0	| WA_Title
		.long	0x8000006A, IDCMP_NEWSIZE+IDCMP_REFRESHWINDOW+IDCMP_GADGETUP+IDCMP_CLOSEWINDOW+IDCMP_VANILLAKEY+IDCMP_RAWKEY
		.long	0x80000079, 0	| WA_PubScreen
		.long	0x8000006C, 0	| WA_Gadgets
		.long	0x8000007D, 0	| WA_Zoom
		.long	0x80000072, 160	| WA_MinWidth: room for the buttons
		.long	0x80000073, 48	| WA_MinHeight
		.long	0x80000074, -1	| WA_MaxWidth: the screen's
		.long	0x80000075, -1	| WA_MaxHeight
		.long	0x80000081, 1	| WA_SizeGadget
		.long	0x80000082, 1	| WA_DragBar
		.long	0x80000083, 1	| WA_DepthGadget
		.long	0x80000084, 1	| WA_CloseGadget
		.long	0x80000089, 1	| WA_Activate
		.long	0x8000008C, 1	| WA_SimpleRefresh
		.long	0x8000008F, 1	| WA_SizeBBottom
		.long	0		| TAG_DONE
imagetags:	.long	SYSIA_DrawInfo, 0
		.long	SYSIA_Size, 0
		.long	SYSIA_Which, 0
		.long	0
titletags:	.long	GA_RelRight, 0
		.long	GA_Image, 0
		.long	GA_Top, 0
		.long	GA_ID, GAD_FULL
		.long	GA_TopBorder, 1
		.long	GA_RelVerify, 1
		.long	0
	.set	FULLIDCMP, IDCMP_MOUSEBUTTONS+IDCMP_REFRESHWINDOW+IDCMP_VANILLAKEY+IDCMP_RAWKEY+IDCMP_INTUITICKS
fullscrtags:	.long	0x80000032, 0	| SA_DisplayID
		.long	0x80000023, 0	| SA_Width
		.long	0x80000024, 0	| SA_Height
		.long	0x80000025, 0	| SA_Depth
		.long	0x8000002D, 0x000F	| SA_Type: CUSTOMSCREEN
		.long	0x80000036, 0	| SA_ShowTitle
		.long	0x80000038, 1	| SA_Quiet
		.long	0x80000037	| SA_Behind: for fullrefit
scrbehind:	.long	0
		.long	0		| TAG_DONE
fullwintags:	.long	0x80000066, 0	| WA_Width
		.long	0x80000067, 0	| WA_Height
		.long	0x80000070, 0	| WA_CustomScreen
		.long	0x8000006A, FULLIDCMP
		.long	0x80000085, 1	| WA_Backdrop
		.long	0x80000088, 1	| WA_Borderless
		.long	0x80000089, 1	| WA_Activate
		.long	0x8000008A, 1	| WA_RMBTrap
		.long	0x8000008C, 1	| WA_SimpleRefresh
		.long	0		| TAG_DONE
diminfo:	.space	88		| struct DimensionInfo
buttontags:	.long	GA_RelRight, 0
		.long	GA_RelBottom, 0
		.long	GA_Image, 0
		.long	GA_ID, 0
		.long	GA_Previous, 0
		.long	GA_BottomBorder, 1
		.long	GA_RelVerify, 1
		.long	0

	.set	PATHSIZE, 512
pathbuf:	.space	PATHSIZE
	.set	PATBUFSIZE, 256
patbuf:		.space	PATBUFSIZE
curname:	.space	108
bestname:	.space	108
endname:	.space	108
	.balign	4
fib:		.space	260		| struct FileInfoBlock
drawerbuf:	.space	PATHSIZE
	.set	TITLESIZE, 256
titlebuf:	.space	TITLESIZE
	.set	DTNAMESIZE, 40
picdtname:	.space	DTNAMESIZE	| of the picture shown
newdtname:	.space	DTNAMESIZE	| and of the one being read
linebuf:	.space	48

dosname:	.asciz	"dos.library"
intuiname:	.asciz	"intuition.library"
aslname:	.asciz	"asl.library"
gfxname:	.asciz	"graphics.library"
dtname:		.asciz	"datatypes.library"
pictname:	.asciz	"datatypes/picture.datatype"
p96name:	.asciz	"Picasso96API.library"
fullword:	.asciz	"FULLSCREEN"
automodeword:	.asciz	"USEAUTOMODE"
uaeresname:	.asciz	"uae.resource"
sysiclass:	.asciz	"sysiclass"
buttonclass:	.asciz	"buttongclass"
title:		.asciz	"DTView"
colon:		.asciz	": "
okgadget:	.asciz	"Ok"
pattern:	.asciz	"#?.(jpg|jpeg|jfif|png|gif|bmp|iff|ilbm|lbm|ham|acbm|pbm|pgm|ppm|pcx|tga|tif|tiff|ico|webp)"
msg_usage:	.ascii	"Usage: DTView [<file>] [FULLSCREEN] [USEAUTOMODE]\n"
		.ascii	"Shows a picture in a window, read by the datatypes; without\n"
		.ascii	"a file it asks for one. In the bottom border: the pictures\n"
		.ascii	"before and after it in its drawer, another file; the button\n"
		.ascii	"in the title bar: full screen. Cursor right or space: the\n"
		.ascii	"next one, cursor left: the one before, F: full screen and\n"
		.ascii	"back. There the left button goes back on the left half, on\n"
		.ascii	"on the right half; the right button or Esc back to the\n"
		.ascii	"window. FULLSCREEN starts there, and they end it then. The\n"
		.ascii	"screen has the largest mode of the Workbench's proportions,\n"
		.ascii	"on uae4arm of the device's;\n"
		.ascii	"USEAUTOMODE: one near the size of each picture. In the window\n"
		.asciz	"Esc ends it.\n"
msg_nointuition: .asciz	"this needs OS 3.0 or later\n"
msg_no020:	.asciz	"this needs a 68020 or better\n"
msg_nop96:	.asciz	"this needs Picasso96API.library\n"
msg_nodt:	.asciz	"this needs datatypes.library\n"
msg_nopict:	.asciz	"this needs picture.datatype 43 or later\n"
msg_notfound:	.asciz	"no such file\n"
msg_unknown:	.asciz	"no datatype knows this file\n"
msg_notpicture:	.asciz	"this file is no picture\n"
msg_cannot:	.asciz	"the datatype cannot read this picture\n"
msg_nopicmem:	.asciz	"not enough memory for the picture\n"
msg_noasl:	.asciz	"no file requester - asl.library 36 or later is needed\n"
msg_nowindow:	.asciz	"the window does not open\n"
msg_notrtg:	.asciz	"the Workbench screen has to be an RTG one\n"
msg_format:	.asciz	"the screen needs 16 or 32 bits\n"
msg_nofull:	.asciz	"no screen of its own opens\n"
		.even
