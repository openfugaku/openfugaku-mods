@ Which stage order a RAW shot takes.
@ Written by hand; ran on an X-T4 (README).

	.syntax unified
	.cpu cortex-a7
	.arm
	.globl	FM_FastClarityStageOrder
	.type	FM_FastClarityStageOrder, %function
	.section .text.fast_clarity_order, "ax", %progbits
	.p2align 2
FM_FastClarityStageOrder:
@ develop-first, the choice of the order: FUN_022190D8 (runs the stages of one job) takes the job's stage list from its table at 0x02219144, "ldr r6, [r3, #4]"; that word becomes a call of this code.
@ Job 0x11 has the list 0F 0D 0E (correct the RAW for the RAF, then develop).  A RAW or RAW + JPEG single shot in P, S, A or M gets 0D 0E 0F (develop first); everything else the stock list.
@ in: r0 job number, r3 row of the job table, r5 task record (+0 context of the shot).  r0..r3, r12 and the flags are free here.  Out: r6 stage list.  No loop, no store, no engine.
        ldr   r6, [r3, #4]
        cmp   r0, #0x11
        bxne  lr
        ldr   r1, [r5]
        ldrb  r2, [r1, #0x5e8]          @ 0 = no RAF: stock leaves the correction out (or needs it first, long-exposure noise reduction)
        cmp   r2, #0
        bxeq  lr
        ldrb  r2, [r1, #0x5b0]          @ exposure mode: 0x21 P, 0x22 S, 0x23 A, 0x24 M; HDR, Advanced Filter, movie, playback and the rest: stock
        sub   r2, r2, #0x21
        cmp   r2, #3                    @ (above 3, also below 0x21: "ls" is false here and "eq" from here on)
        ldrbls r2, [r1, #0x5ac]         @ 0 = single; bursts, brackets, multiple exposure: stock
        cmpls r2, #0
        ldrbeq r2, [r1, #0x3b]          @ 0 = the buffer plan of an ordinary shot (others give the RAW back behind stage 0E)
        cmpeq r2, #0
        ldrbeq r2, [r1, #0x617]         @ multiple exposure
        cmpeq r2, #0
        ldrbeq r2, [r1, #0xbbe]         @ 1 = the RAW is a crop already
        cmpeq r2, #0
        ldreq r2, [r1, #0x60]           @ the RAW record's flags: bit 8 = stage 0F will cut the crop and set +0xbbe, which later stages read: must stay first
        tsteq r2, #0x100
        bxne  lr
        ldrb  r2, [r1, #0xa29]          @ 3, 4 = a dark frame is taken off (long-exposure noise reduction): stock
        cmp   r2, #3
        bxhs  lr
        ldr   r2, [r1, #0xb80]          @ sensor mode: only those that read the full sensor (rows 01, 13, 27..2A of the table at 0x025E6988); the crop modes: stock
        cmp   r2, #1
        cmpne r2, #0x13
        subne r2, r2, #0x27
        cmpne r2, #3
        adrls r6, list
        bx    lr
list:   .byte 0x0d, 0x0e, 0x0f, 0x9d, 0x9e, 0, 0, 0
