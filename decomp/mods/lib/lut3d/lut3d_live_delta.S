/* The A7 live worker keeps the scalar span walk and maps four exact pairs
 * at once when a half-span is too detailed to share a lookup. */
#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
.syntax unified
.arm

#include "lut3d_rgb_lookup.inc"

.section .text.FM_Lut3dLiveDelta,"ax"
.global FM_Lut3dLiveDelta
.type FM_Lut3dLiveDelta,%function
FM_Lut3dLiveDelta:
    RGB_DELTA_WALK FM_Lut3dNeonExact4
.ltorg
.size FM_Lut3dLiveDelta, .-FM_Lut3dLiveDelta
#endif
