@ The final resize left out at size L, and the photo buffer kept for it.
@ Written by hand; ran on an X-T4 (README).

	.syntax unified
	.cpu cortex-a7
	.arm
	.type	x_021C815C, %function
	.equ	x_021C815C, 0x021C815C
	.type	x_021D3C90, %function
	.equ	x_021D3C90, 0x021D3C90
	.globl	FM_FastClarityPointAtPhoto
	.type	FM_FastClarityPointAtPhoto, %function
	.globl	FM_FastClarityKeepAfter16
	.type	FM_FastClarityKeepAfter16, %function
	.globl	FM_FastClarityKeepAfter18
	.type	FM_FastClarityKeepAfter18, %function
	.globl	FM_FastClarityReleasePhoto
	.type	FM_FastClarityReleasePhoto, %function
	.section .text.fast_clarity_point, "ax", %progbits
	.p2align 2
FM_FastClarityPointAtPhoto:
@ Final resize to the photo's size (FUN_021A62B8, call at 0x021A64EC): when the photo is Clarity's output cut out 1 : 1 (size L), the pass is left out and the
@ output record points into Clarity's output: photo pixel (0, 0) = O + first line * pitch + first pixel * 2.  Everything else goes to the stock pass.
@ in: r0 context, r1, r2 source record (+0x0C pitch, +0x1C / +0x20 first pixel / line, doubled, +0x24 cut-out width), r3 output record, stack: as FUN_021C815C;
@ r4 parameter block, r7 resize mode (0 = stage 0x16).  r6, r8, r9 are free in the caller from here on.
        ldrb  r6, [r0, #0x5b0]
        cmp   r6, #0x2c                 @ HDR: stock (r6 stays, not 0)
        ldrbne r6, [r0, #0x3b]          @ 0 = a shot, not a RAW conversion (those free the buffer elsewhere)
        orrs  r6, r6, r7
        ldreq r6, [r2, #0xc]
        cmpeq r6, #0x3400               @ only Clarity's output has this pitch
        ldreq r8, [r2]
        cmpeq r8, #0                    @ in bank 0 (photos piled up in front of the coder: 1 or 2): the ARM always sees it, and lib/still-passes takes it
        ldreq r8, [r4, #0x110]          @ last output pixel
        ldreq r9, [r2, #0x24]
        subeq r9, r9, #1
        cmpeq r8, r9                    @ as wide as the cut-out: step 1.0
        bne   x_021C815C
        ldr   r8, [r2, #0x20]
        ldr   r9, [r2, #4]
        mul   r8, r6, r8
        add   r9, r9, r8, lsr #1
        ldr   r8, [r2, #0x1c]
        add   r9, r9, r8
        tst   r9, #15                   @ the engines read from 16-byte steps only (crop modes may miss that)
        bne   x_021C815C
        str   r9, [r3, #4]
        ldr   r8, [r2]
        str   r8, [r3]                  @ memory bank
        str   r6, [r3, #0xc]
        ldr   r8, [r3, #0x14]
        mul   r8, r6, r8
        str   r8, [r3, #8]
        mov   r0, #1
        bx    lr
FM_FastClarityKeepAfter16:
@ Buffer plan, release of Clarity's output (53/20) after stage 0x16 (first entry) / 0x18 (second): not while the photo's record points into it; it then goes with
@ the frame's last buffers, as the photo buffer 23/0 does in stock.  Otherwise stock's own conditions.   r0 = job, [r0] = context, +0xE0 = pitch of the photo's record
        movw  ip, #0xa6e4
        b     1f
FM_FastClarityKeepAfter18:
        movw  ip, #0xa758
1:      movt  ip, #0x0221
        ldr   r3, [r0]
        ldr   r3, [r3, #0xe0]
        cmp   r3, #0x3400
        moveq r0, #0
        bxeq  lr
        bx    ip
FM_FastClarityReleasePhoto:
@ End of a frame's work with the photo buffer (FUN_021DC9B4, its call of FUN_021D3C90 at 0x021DD32C): when 23/0 is given back, Clarity's output 53/20 goes with it (a second release of a buffer that is gone does nothing).
@ The same nine instructions as resize-work/release_a.s + release_b.s, in one piece.      in: r0 frame's buffer list, r1 pool, r2 index
        push  {r0, r1, r2, lr}
        bl    x_021D3C90
        pop   {r0, r1, r2, lr}
        eor   r1, r1, #0x23
        orrs  r1, r1, r2
        bxne  lr
        mov   r1, #0x53
        mov   r2, #20
        b     x_021D3C90
