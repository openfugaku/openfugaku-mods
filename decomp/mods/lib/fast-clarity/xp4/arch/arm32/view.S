@ Live view and the picture engine; the menu's and the display's question.
@ Written by hand; ran on an X-T4 (README). The rule for bursts is newer than that.

	.syntax unified
	.cpu cortex-a7
	.arm
	.type	x_012ED628, %function
	.equ	x_012ED628, 0x012ED628
	.type	x_012ED640, %function
	.equ	x_012ED640, 0x012ED640
	.type	x_01028158, %function
	.equ	x_01028158, 0x01028158
	.type	x_021DC050, %function
	.equ	x_021DC050, 0x021DC050
	.type	x_02191D18, %function
	.equ	x_02191D18, 0x02191D18
	.type	x_02224778, %function
	.equ	x_02224778, 0x02224778
	.globl	FM_FastClarityMenuAsks
	.type	FM_FastClarityMenuAsks, %function
	.globl	FM_FastClarityDisplayAsks
	.type	FM_FastClarityDisplayAsks, %function
	.globl	FM_FastClarityPhotoFlag
	.type	FM_FastClarityPhotoFlag, %function
	.globl	FM_FastClarityRules
	.type	FM_FastClarityRules, %function
	.globl	FM_FastClarityReviewAdopt
	.type	FM_FastClarityReviewAdopt, %function
	.globl	FM_FastClarityReviewEarly
	.type	FM_FastClarityReviewEarly, %function
	.globl	FM_FastClarityReviewLate
	.type	FM_FastClarityReviewLate, %function
	.globl	FM_FastClarityRowJpeg
	.type	FM_FastClarityRowJpeg, %object
	.globl	FM_FastClarityRowRaf
	.type	FM_FastClarityRowRaf, %object
	.globl	FM_FastClarityViewClear
	.type	FM_FastClarityViewClear, %function
	.globl	FM_FastClarityViewCopy1
	.type	FM_FastClarityViewCopy1, %function
	.globl	FM_FastClarityViewCopy2
	.type	FM_FastClarityViewCopy2, %function
	.section .text.fast_clarity_view, "ax", %progbits
	.p2align 2
@ Live view and the picture engine MIX.
@ par1 lets live view come back while a Clarity photo is still being worked on.  With DIGITAL SPLIT IMAGE, with PERFORMANCE = BOOST / low light priority and with a filter live view blends its own pictures with the engine that the photo's
@ halo needs, and it does not ask.  So a photo that is taken with one of these settings is treated as Fujifilm treats it: live view and shutter come back when the files are made.  And while a photo that was taken WITHOUT them still needs the engine,
@ live view does not begin to use the engine, whatever is set meanwhile: it starts without split image / sum of frames / filter, and has them again from its next start on.
@ One loop, over the firmware's own 128 photo records (`held`), 128 rounds at most.  Stores: what the replaced calls store, three bytes of live view's own settings blocks, and two spare bits of the photo's flags.  Nothing of its own changes in RAM.

@ --- instead of memcpy (0x012ED628) at the nine calls that copy live view's first settings block, 0x031EEA74: as in par1 the Clarity level becomes "0"; and while a photo needs the engine the filter becomes "none"
FM_FastClarityViewCopy1:
        push  {r4, lr}
        mov   r4, r0
        bl    x_012ED628
        b     1f
@ --- instead of memset (0x012ED640) at the one call that clears it
FM_FastClarityViewClear:
        push  {r4, lr}
        mov   r4, r0
        bl    x_012ED640
1:      ldr   r3, block
        cmp   r4, r3
        bne   2f
        mov   r2, #5
        strb  r2, [r3, #0x16]
        bl    held
        moveq r2, #0
        strbeq r2, [r4, #0x2C]
2:      mov   r0, r4
        pop   {r4, pc}

@ --- instead of memcpy at the seven calls that copy the second block, 0x031EEAAC: +0x0C split image, +0x3E sum of frames
FM_FastClarityViewCopy2:
        push  {r4, lr}
        mov   r4, r0
        bl    x_012ED628
        bl    held
        moveq r2, #0
        strbeq r2, [r4, #0x0C]
        strbeq r2, [r4, #0x3E]
        mov   r0, r4
        pop   {r4, pc}

@ --- Z = 1: a photo in work that was planned without waiting still needs the engine.  Asked of every record, not of the newest photo only: which photo was looked at last, or is done first, does not matter then.  A record counts when it says
@     "decided: without waiting" (flag 0x5E set, 0x5F not; both go when the record is given to another photo, 0x021DEB7C, and when the firmware gives up the photo's plan, 0x021F5F28) and neither "Clarity is over" (mark 0x5D) nor "the photo
@     is finished" (mark 0xD3, which the firmware sets only when every planned act is done, 0x021E5418).  With no photo in work the answer is no without looking: a record of a photo that was broken off holds nothing for ever.
@     Also Z = 1: drive CL / CH with Clarity set (only a card with par2 allows that): there live view runs between the photos of a burst.  Changes r0 .. r3
held:
        ldr   r3, live
        ldrb  r0, [r3, #4]
        cmp   r0, #1
        bne   6f
        ldrb  r0, [r3, #0x5B5]
        cmp   r0, #0
        beq   6f
        cmp   r0, r0
        bx    lr
6:      ldr   r3, inwork
        ldr   r3, [r3]
        cmp   r3, #0
        beq   3f
        ldr   r3, words
        mov   r1, #128
7:      ldr   r0, [r3]
        and   r0, r0, #0xC0000000
        cmp   r0, #0x40000000
        bne   8f
        ldr   r0, [r3, #0x2C]
        tst   r0, #0x20000000
        ldreq r0, [r3, #0x3C]
        tsteq r0, #0x00080000
        bxeq  lr
8:      add   r3, r3, #0x1480
        add   r3, r3, #0x8
        subs  r1, r1, #1
        bne   7b
3:      cmp   sp, #0
        bx    lr

@ --- Z = 0: with the settings at r3 live view uses the engine.  Changes r0, r1
uses:
        ldrh  r0, [r3, #0xAA]           @ IMAGE DISP. 0x9B (0.5 and 1.5 SEC) is asked first: such a photo is special unless its row of photos takes the quick way
        cmp   r0, #0x9B
        bne   others
        ldr   r0, review
        ldrb  r0, [r0]                  @ `now`
        cmp   r0, #1
        bx    lr
others:
        ldrb  r0, [r3, #0x551]
        cmp   r0, #1
        beq   4f
        ldrb  r0, [r3, #0x561]
        ldrb  r1, [r3, #0x562]
        cmp   r0, #1
        cmpeq r1, #3
        beq   4f
        ldrh  r0, [r3, #0xAA]           @ IMAGE DISP. 0x9C CONTINUOUS (0x86 OFF).  Such a photo waits for its files anyway; told "Clarity: yes", the display waits for the finished photo and shows it
        cmp   r0, #0x9C                 @ (0x9B: only ReviewAdopt and Rules ask here with it, and mean the settings around this line)
        beq   4f
        ldrb  r0, [r3, #0x53C]
        cmp   r0, #0
        bx    lr
4:      cmp   sp, #0
        bx    lr

@ --- the menu side's question "is there Clarity?" (0x01FCAAC4, was ldrb r3, [r3, #0x5b5]; r3 = the live settings): no, but with these settings as it stands there
FM_FastClarityMenuAsks:
        mov   r12, lr
        bl    uses
        ldrbne r3, [r3, #0x5B5]
        moveq r3, #0
        bx    r12

@ --- the display's question (0x02191D14, was ldrb r0, [r3, #0x5b5]; r3 = the photo's settings).  Reached by a plain branch: lr belongs to the function around it
FM_FastClarityDisplayAsks:
        mov   r12, lr
        bl    uses
        ldrbne r0, [r3, #0x5B5]
        moveq r0, #0
        mov   lr, r12
        b     x_02191D18

@ --- instead of 0x02224778 at 0x021F5D28, "this photo has Clarity" (flag 0x22; r0 = the photo's flags): the first time also the spare flag 0x5E, "decided", and with these settings the spare flag 0x5F, which the two conditions behind this
@     code ask for.  The firmware wipes flags 0 .. 0x45 and sets them again whenever it looks at a photo in work (0x021F5F28 -> 0x021DEAF8), so flag 0x22 can't say "asked before"; 0x5E and 0x5F stay.
@     What was decided first stays, whatever is changed in the menu meanwhile
FM_FastClarityPhotoFlag:
        push  {r4, r5, r6, lr}
        mov   r4, r0
        bl    x_02224778
        ldr   r5, [r4, #8]
        tst   r5, #0x40000000
        bne   5f
        ldr   r3, live
        bl    uses
        orr   r5, r5, #0x40000000
        ldr   r0, [r4]                  @ (Z stays) a burst photo, flag 2, never waits: it can begin behind a single photo whose review is not over, and `now` is still that photo's
        and   r0, r0, #4
        orrne r5, r5, #0x80000000
        cmp   r0, #0
        bicne r5, r5, #0x80000000
        str   r5, [r4, #8]
5:      pop   {r4, r5, r6, pc}

@ --- the quick review.  FM_FastClarityReview, two bytes: `now` [0], `option` [1] (the setting of the mod fast-clarity: 1 = quick).  With `now` a photo with Clarity takes the review path of a photo without: the camera's own quick picture, the
@     shutter free behind it, the finished photo is not shown.  Only ReviewAdopt writes `now`: instead of `bl 0x021DC050` at 0x021EA35C, where the camera makes the record of a photo (r0 = its number, all that this function takes; the photo does not
@     count as "in work" yet).  With no other photo in work the option is read, once, for this photo and all that begin before the last of them is stored: the display cannot tell photos apart, so one answer has to hold for all of them.  Quick only
@     with IMAGE DISP. 0.5 / 1.5 SEC and without split image, BOOST low light and filter.  A burst (drive CL / CH) is always quick: Fujifilm's bursts have no Clarity, so that is their review.  Keeps r0 and lr
@     And only when the display will see the same IMAGE DISP.: it asks a copy of the settings, at [0x02D0FA0C], and with CONTINUOUS there and `now` 1 it would wait for a finished picture that never comes.  The pointer is compared, not followed: at
@     start it is 0, until the first recording mode (0x02180D50 is its only store); 0 or anything else means the slow way
FM_FastClarityReviewAdopt:
        push  {r0, lr}
        ldr   r3, inwork
        ldr   r3, [r3]
        cmp   r3, #0
        bne   1f
        ldr   r3, live
        ldrh  r0, [r3, #0xAA]
        cmp   r0, #0x9B
        bleq  others
        ldreq r1, shown                 @ (from here on every step only while all before it said yes, Z = 1)
        ldreq r1, [r1]
        ldreq r2, copy
        cmpeq r1, r2
        ldrheq r1, [r2, #0xAA]
        cmpeq r1, #0x9B
        ldr   r2, review
        bne   2f
        ldrb  r1, [r2, #1]
        ldrb  r0, [r3, #4]              @ drive: 1 = CL, CH
        cmp   r0, #1
        cmpne r1, #1
2:      moveq r1, #1
        movne r1, #0
        strb  r1, [r2]
1:      pop   {r0, lr}
        b     x_021DC050
@ --- instead of `ldrb r3, [rN, #0x9DA]` ("this photo's Clarity") in the two questions about the review: 0x021D4988 "quick picture?" (flag 0x18 / 0x17), 0x021DB818 "finished picture?" (0x19 / 0x1A).  With `now` as for Clarity 0.  Both or none:
@     with one alone the display waits for a picture that nobody makes, or gets one that it does not expect, and the camera's helpers look for it without end.  Changes r2, r3 and the flags
FM_FastClarityReviewEarly:
        ldrb  r3, [r6, #0x9DA]
        ldr   r2, [r6, #0x5DC]
        b     1f
FM_FastClarityReviewLate:
        ldrb  r3, [r5, #0x9DA]
        ldr   r2, [r5, #0x5DC]
1:      uxth  r2, r2                    @ the photo's own IMAGE DISP. (live settings + 0xAA): only 0.5 / 1.5 SEC has the quick review, also when `now` is an earlier photo's
        cmp   r2, #0x9B
        ldreq r2, review
        ldrbeq r2, [r2]
        cmpeq r2, #1
        moveq r3, #0
        bx    lr

@ --- which rules hold for the setting Clarity: a branch from 0x01028154 in 0x010280F4, in front of its one call of the firmware's rule reader for Clarity (0x01028158, bl 0x01122AAC).  That call stays and runs behind us.
@ Fujifilm's first row says "drive = continuous (CL, CH): Clarity 0".  That row is left out (the reader starts at row 2 and gets one row less) only while
@   - the shot scheduler uses our list (burst.c), which knows how to plan a burst photo with Clarity: neither change can act without the other; and
@   - live view does not need the picture engine itself, and IMAGE DISP. is not CONTINUOUS (`others`): with these settings a burst stays without Clarity, as Fujifilm has it.
@ Never in the electronic shutter's 1.25x burst crop (settings block, r0, + 0x8A = 0; always worked out before Clarity): for that sensor mode Fujifilm has no Clarity size row (stage 0x1B), so its rules stay as they are.
@ SPORTS FINDER on the mechanical shutter is another byte (+ 0x8D) and has a size row of its own.
@ Everything else goes to the reader as it came; no loop, no store but the row count in the caller's own argument.
FM_FastClarityRules:
        ldrb  r12, [r0, #0x8A]
        sub   r0, r11, #0x14            @ the instruction that stood at the site
        cmp   r12, #0
        beq   x_01028158                @ the electronic shutter's burst crop: Fujifilm's rows as they are
        push  {r0, r1, r2, r3, r4, lr}
        ldr   r4, user
        ldr   r4, [r4]
        ldr   r12, list
        cmp   r4, r12
        bne   1f
        ldr   r4, found
        ldr   r4, [r4, #4]              @ install.c: a word of ours is missing.  (Before it has looked: 0, so that a camera switched on with the dial at CL has Clarity at once)
        cmp   r4, #0
        bne   1f
        ldr   r3, live
        bl    others
1:      pop   {r0, r1, r2, r3, r4, lr}
        addeq r3, r3, #56
        moveq r12, #4
        streq r12, [sp, #0]
        b     x_01028158

user:   .word 0x025EF5D4
list:   .word FM_FastClarityBurstList
review: .word FM_FastClarityReview
found:  .word FM_FastClarity_installed
shown:  .word 0x02D0FA0C
copy:   .word 0x01ABD79C
block:  .word 0x031EEA74
inwork: .word 0x036792D8
live:   .word 0x01AF2808
@ word 2 of the flags (0x40 .. 0x5F) of record 0; +0x2C the marks 0x40 .. 0x5F, +0x3C the marks 0xC0 .. 0xDF; one record is 0x1488 bytes
words:  .word 0x03682D30
@ --- conditions of the two rows "live view may come back" (act 0x83): JPEG and flag 0x5F, RAF and flag 0x5F
	.section .rodata.fast_clarity_view, "a", %progbits
	.p2align 2
FM_FastClarityRowJpeg:   .word 0x0E, 0x5F, 0xFFFFFFFF
FM_FastClarityRowRaf:    .word 0x0F, 0x5F, 0xFFFFFFFF
