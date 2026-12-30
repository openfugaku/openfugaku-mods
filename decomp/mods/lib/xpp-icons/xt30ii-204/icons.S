/* X-T30 II 2.04 UILIB accepts indices through 0xf40 inclusive. The final
 * record at 0x7703ec is the only one in the second table. The next encodable
 * cmp immediate is 0xf50; the linker pads all sixteen new slots. */
#include "x70mod.h"
.syntax unified
.arm
.global __xpp_icon_record_size, __xpp_icon_id_base, __xpp_icon_max_count
.set __xpp_icon_record_size, 12
.set __xpp_icon_id_base, 0xff000f41
.set __xpp_icon_max_count, 16

.section .xpp.icons_head, "a"
.balign 4
.global xpp_icon_table
xpp_icon_table:
    .hword 20, 24
    .word 1, icon_last_gvff

.macro bound site
    .pushsection .x70mod.strings, "a"
.Lbound\@:
    .asciz "\site icon bound"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \site
    cmp r3, #0xf50
    .word 0xe3530d3d, .Lbound\@
    .popsection
.endm

/* All four getters branch to a separate last-table block at +0x48. */
.macro getter fn, rt
    bound \fn + 0xc
    .pushsection .x70mod.strings, "a"
.Llow\@:
    .asciz "\fn low"
.Lhigh\@:
    .asciz "\fn high"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \fn + 0x48
    movw r\rt, #:lower16:xpp_icon_table
    .word 0xe30003ec | (\rt << 12), .Llow\@
    .word X70MOD_KIND_WORD, \fn + 0x4c
    movt r\rt, #:upper16:xpp_icon_table
    .word 0xe3400077 | (\rt << 12), .Lhigh\@
    .popsection
.endm

getter icon_width, 2
getter icon_height, 3
getter icon_kind, 3
getter icon_data, 3

/* The nine other add #0x1000000 / cmp #0xf40 pairs in this overlay. */
bound 0x3b21200
bound 0x3b23048
bound 0x3b23384
bound 0x3b235e8
bound 0x3b23d44
bound 0x3eb2048
bound 0x3eb20cc
bound 0x3eb70dc
bound 0x3eb71c8

/* The text guard owns the dynamic-id and icon tests at 0x3eb6bd0..d4.
 * Extend only their rejected range on resume. All ids reaching this tail
 * are nonzero; leaving r0 intact on acceptance is equivalent to movls r0,#1
 * because the following movhi r0,#0; cmp r0,#0 normalizes to 0xff or 1. */
.pushsection .x70mod.strings, "a"
.Llines_bound:
    .asciz "0x3eb6bd8 icon line-count bound"
.popsection
.pushsection .x70mod.hooks, "a"
.balign 4
    .word X70MOD_KIND_WORD, 0x3eb6bd8
    cmphi r3, #0xf50
    .word 0x93a00001, .Llines_bound
.popsection
