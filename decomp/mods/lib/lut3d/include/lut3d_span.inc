/* lib/lut3d's span walk (lut3d.h, lut3d_rgb_delta): one lookup per 8 words at their byte mean, per 4
 * words past sad8 and per word past sad4, its change added to every word, saturated. A kernel includes this
 * after .syntax and passes its own lookup macro: in r4 or r12 the word, out r4 the positive and r5 the
 * negative byte change; it may clobber r2, r5-r12 and lr, and keeps r0 (the kernel's struct), r1 (words) and
 * r3 (loaded by ENTER from the struct at `nodes`). [sp, #12] holds the kernel's fourth argument for the
 * lookup, and [sp, #48] the kernel's r12 at ENTER. The lookup macro's second argument is the words its word is
 * the mean of: 8, 4 or 1. DETECT8 with ends=1 sums words 0, 2, 5 and 7 only, and DETECT8 and EDGES with
 * ends=1 also send a span down whose first and last words' chroma differ by more than an eighth of its threshold. */
.macro ENTER nodes
    push {r0, r1, r2, r3, r4-r12, lr} @ [sp] span-8 end, [sp, #4] span end, [sp, #8] end, [sp, #12] fourth argument
    cmp r1, r2
    beq 9f
    ldr r3, [r0, #\nodes]       @ the lookup table
.endm

.macro LEAVE
9:
    pop {r0, r1, r2, r3, r4-r12, pc}
.endm

@ Only the live NEON worker selects the vector form.
.macro APPLY4 end, vector
.ifnb \vector
    vdup.32 q2, r4
    vdup.32 q3, r5
    vld1.8 {d0-d1}, [r1]
    vqadd.u8 q0, q0, q2
    vqsub.u8 q0, q0, q3
.ifnb \end
    ldr r2, \end
.endif
    vst1.8 {d0-d1}, [r1]!
.else
    ldm r1, {r6, r7, r8, r9}
    uqadd8 r6, r6, r4
    uqadd8 r7, r7, r4
    uqadd8 r8, r8, r4
    uqadd8 r9, r9, r4
    uqsub8 r6, r6, r5
    uqsub8 r7, r7, r5
    uqsub8 r8, r8, r5
    uqsub8 r9, r9, r5
.ifnb \end
    ldr r2, \end                @ the loop's end, before the store so the compare after it does not wait
.endif
    stmia r1!, {r6, r7, r8, r9}
.endif
.endm

.macro APPLY8 end, vector
.ifnb \vector
    vdup.32 q2, r4
    vdup.32 q3, r5
    vld1.8 {d0-d3}, [r1]
    vqadd.u8 q0, q0, q2
    vqadd.u8 q1, q1, q2
    vqsub.u8 q0, q0, q3
    vqsub.u8 q1, q1, q3
.ifnb \end
    ldr r2, \end
.endif
    vst1.8 {d0-d3}, [r1]!
.else
    ldm r1, {r6-r12, lr}
    uqadd8 r6, r6, r4
    uqadd8 r7, r7, r4
    uqadd8 r8, r8, r4
    uqadd8 r9, r9, r4
    uqadd8 r10, r10, r4
    uqadd8 r11, r11, r4
    uqadd8 r12, r12, r4
    uqadd8 lr, lr, r4
    uqsub8 r6, r6, r5
    uqsub8 r7, r7, r5
    uqsub8 r8, r8, r5
    uqsub8 r9, r9, r5
    uqsub8 r10, r10, r5
    uqsub8 r11, r11, r5
    uqsub8 r12, r12, r5
    uqsub8 lr, lr, r5
.ifnb \end
    ldr r2, \end
.endif
    stmia r1!, {r6-r12, lr}
.endif
.endm

@ The 8 words at base: r5-r11 (r4 then holds sad8), their mean word in r12 (the
@ tree's independent halves first), and flags of the USAD8 sum (lr) against
@ lut->sad8: hi takes the edge path. The sum runs in two chains (r2, lr), so no
@ USADA8 waits on the one before it. ends: the sum takes words 0, 2, 5 and 7, and hi also where the chroma
@ of words 0 and 7 differs by more than sad8 / 8: an edge that crosses the span puts its sides there. As many
@ instructions as the sum of all 8.
.macro DETECT8 base, sad8, ends=0
    ldm \base, {r4-r11}
    uhadd8 r12, r4, r5
    uhadd8 lr, r6, r7
    uhadd8 r2, r8, r9
    uhadd8 r12, r12, lr
    uhadd8 lr, r10, r11
    uhadd8 lr, r2, lr
    uhadd8 r12, r12, lr         @ mean word
.if \ends
    usad8 lr, r4, r12
    usad8 r2, r6, r12
    pkhtb r5, r4, r11, asr #16  @ Cb Cr of the first word over the last's
    ldr r4, [r0, #\sad8]
    usada8 lr, r9, r12, lr
    usada8 r2, r11, r12, r2
    ror r6, r5, #16
    usad8 r5, r5, r6            @ twice the ends' chroma difference
    add lr, lr, r2
    cmp lr, r4
    cmpls r5, r4, lsr #2        @ twice sad8 / 8
.else
    usad8 lr, r4, r12
    ldr r4, [r0, #\sad8]        @ sad8, early: the passing path reloads the words and the edges load their own
    usad8 r2, r5, r12
    usada8 lr, r6, r12, lr
    usada8 r2, r7, r12, r2
    usada8 lr, r8, r12, lr
    usada8 r2, r9, r12, r2
    usada8 lr, r10, r12, lr
    usada8 r2, r11, r12, r2
    add lr, lr, r2
    cmp lr, r4
.endif
.endm

@ Spans past sad8 at r1 (label 3), returning to 2b: per 4 words, and per
@ word past sad4.
.macro EDGES lookup, sad4, exact_quad, ends=0
3:
    add r2, r1, #32
    str r2, [sp]
4:
    ldm r1, {r4, r5, r6, r7}
    ldr r10, [r0, #\sad4]
    uhadd8 r8, r4, r5
    uhadd8 r9, r6, r7
    uhadd8 r8, r8, r9
    usad8 r9, r4, r8
    usada8 r9, r5, r8, r9
    usada8 r9, r6, r8, r9
    usada8 r9, r7, r8, r9
.if \ends
    pkhtb r5, r4, r7, asr #16   @ the same test on words 0 and 3
    ror r6, r5, #16
    usad8 r5, r5, r6
    cmp r9, r10
    cmpls r5, r10, lsr #2
.else
    cmp r9, r10
.endif
    bhi 6f
    mov r4, r8
    \lookup r4, 4
    APPLY4 [sp], \exact_quad
    cmp r1, r2
    bne 4b
    b 2b
5:
    ldr r2, [sp]
    cmp r1, r2
    bne 4b
    b 2b
6:
.ifnb \exact_quad
    @ The four-pair helper uses the same packed rounding as the scalar lookup.
    ldr r2, [sp, #12]
    push {r0, r1, r3, r12}
    bl \exact_quad
    pop {r0, r1, r3, r12}
    add r1, r1, #16
    b 5b
.else
    add r2, r1, #16
    str r2, [sp, #4]
7:
    ldr r4, [r1]
    \lookup r4, 1
    ldr r6, [r1]
    ldr r2, [sp, #4]
    uqadd8 r6, r6, r4
    uqsub8 r6, r6, r5
    str r6, [r1], #4
    cmp r1, r2
    bne 7b
    b 5b
.endif
.endm
