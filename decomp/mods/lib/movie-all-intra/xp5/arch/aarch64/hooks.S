/* Mid-function thunks: each replaces the `adrp x0` of the "MOV H.265" template
 * in a codec block and resumes at the block's draw call. x0 holds the codec
 * setting value less 3; w1..w6 already hold the draw arguments. The thunk keeps
 * x1..x17 and x30 across the C call. NZCV is dead: a call follows. */
#include "fm_hook.h"
        .arch armv8-a

        .macro MARK name, h265, all_intra, back
        .section .text.\name, "ax", %progbits
        .balign 4
\name:
        stp     x30, x1, [sp, #-144]!
        stp     x2, x3, [sp, #16]
        stp     x4, x5, [sp, #32]
        stp     x6, x7, [sp, #48]
        stp     x8, x9, [sp, #64]
        stp     x10, x11, [sp, #80]
        stp     x12, x13, [sp, #96]
        stp     x14, x15, [sp, #112]
        stp     x16, x17, [sp, #128]
        adrp    x1, \h265
        add     x1, x1, :lo12:\h265
        adrp    x2, \all_intra
        add     x2, x2, :lo12:\all_intra
        bl      FM_MovieAllIntraXp5_template
        ldp     x16, x17, [sp, #128]
        ldp     x14, x15, [sp, #112]
        ldp     x12, x13, [sp, #96]
        ldp     x10, x11, [sp, #80]
        ldp     x8, x9, [sp, #64]
        ldp     x6, x7, [sp, #48]
        ldp     x4, x5, [sp, #32]
        ldp     x2, x3, [sp, #16]
        ldp     x30, x1, [sp], #144
        b       \back
        .size   \name, . - \name
        .endm

        MARK    FM_MovieAllIntraXp5_a, xm5_osd_tpl_h265_a, xm5_osd_tpl_alli_a, xm5_osd_codec_block_a + 0x20
        MARK    FM_MovieAllIntraXp5_b, xm5_osd_tpl_h265_b, xm5_osd_tpl_alli_b, xm5_osd_codec_block_b + 0x20

fm_hook_insn xm5_osd_codec_block_a + 0x18, FM_MovieAllIntraXp5_a, 0xb00025c0, FM_PHASE_OVERLAYS
fm_hook_insn xm5_osd_codec_block_b + 0x18, FM_MovieAllIntraXp5_b, 0xf00025c0, FM_PHASE_OVERLAYS
