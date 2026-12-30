/* profile_copy_template copies a 5-byte constant to the stack before each
 * s53c_scale_geometry_ratio divide, 63,000 times per second of live view,
 * through the general memcpy. Five byte moves do the same; r0 still returns
 * the destination, as memcpy's does. */
#include "x70mod.h"

    .syntax unified
    .arm
    .text

    fm_hook_bl profile_copy_template+0x14, FM_copyProfileTemplate

    .align 2
    .global FM_copyProfileTemplate
    .type FM_copyProfileTemplate, %function
FM_copyProfileTemplate:
    ldrb r2, [r1]
    strb r2, [r0]
    ldrb r2, [r1, #1]
    strb r2, [r0, #1]
    ldrb r2, [r1, #2]
    strb r2, [r0, #2]
    ldrb r2, [r1, #3]
    strb r2, [r0, #3]
    ldrb r2, [r1, #4]
    strb r2, [r0, #4]
    bx lr
    .size FM_copyProfileTemplate, . - FM_copyProfileTemplate
