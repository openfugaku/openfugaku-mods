#include "lut3d_dense.h"

.syntax unified
.arm

.macro CHROMA word, index, cb
    ubfx \cb, \word, #(24 - LUT3D_DENSE_CB_BITS), #LUT3D_DENSE_CB_BITS
    lsr \index, \word, #(32 - LUT3D_DENSE_CR_BITS)
    orr \index, \cb, \index, lsl #LUT3D_DENSE_CB_BITS
.endm

/* QADD8 is signed. XOR with 128 maps unsigned samples to the signed
 * interval before addition and restores unsigned codes after saturation. */
.macro APPLY word, delta
    eor \word, \word, r4
    qadd8 \word, \word, \delta
    eor \word, \word, r4
    str \word, [r1], #4
.endm

.section .text.FM_Lut3dDenseMean,"ax"
.global FM_Lut3dDenseMean
.type FM_Lut3dDenseMean,%function
FM_Lut3dDenseMean:
    cmp r1, r2
    bxeq lr
    push {r4, r5, r6, lr}
    movw r4, #0x8080   @ chroma bias 0x80 in every byte
    movt r4, #0x8080
1:
    ldr r3, [r1]
    uxtb r5, r3
    CHROMA r3, ip, r6
    uxtab r5, r5, r3, ror #8
    lsr r5, r5, #(9 - LUT3D_DENSE_Y_BITS)
    orr r5, r5, ip, lsl #LUT3D_DENSE_Y_BITS
    ldr r5, [r0, r5, lsl #2]
    APPLY r3, r5
    cmp r1, r2
    bne 1b
    pop {r4, r5, r6, pc}
.ltorg
.size FM_Lut3dDenseMean, .-FM_Lut3dDenseMean

.section .text.FM_Lut3dDensePair,"ax"
.global FM_Lut3dDensePair
.type FM_Lut3dDensePair,%function
FM_Lut3dDensePair:
    cmp r1, r2
    bxeq lr
    push {r4-r8, lr}
    movw r4, #0x8080   @ chroma bias 0x80 in every byte
    movt r4, #0x8080
1:
    ldr r3, [r1]
    CHROMA r3, ip, r6
    ubfx r5, r3, #(8 - LUT3D_DENSE_Y_BITS), #LUT3D_DENSE_Y_BITS
    add ip, r0, ip, lsl #(LUT3D_DENSE_Y_BITS + 2)
    ubfx r6, r3, #(16 - LUT3D_DENSE_Y_BITS), #LUT3D_DENSE_Y_BITS
    ldr r7, [ip, r5, lsl #2]
    ldr r8, [ip, r6, lsl #2]
    shadd8 r5, r7, r8
    bfi r5, r7, #0, #8
    bfi r5, r8, #8, #8
    APPLY r3, r5
    cmp r1, r2
    bne 1b
    pop {r4-r8, pc}
.ltorg
.size FM_Lut3dDensePair, .-FM_Lut3dDensePair
