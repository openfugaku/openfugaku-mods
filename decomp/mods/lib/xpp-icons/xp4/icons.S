/* Word patches that let stock code draw the mod icons on the X-Processor 4 bodies whose icon
 * getters are located rows of the body's mod-symbol fact: the X-T4 2.12 and the X-S10 3.11
 * (xpp_icons.h, README.md).
 *
 * The four icon getters (UILIB) are the X-T3's (xt3-511/icons.S) with other numbers: an id
 * 0xff000000 + n is an icon for n <= bound, n < bound reads the main table (icon_table) and
 * n == bound a second table of one record (icon_last_table: 20x24 GVFF). The bound is the
 * target field icon_stock_bound (0xe84 on the X-T4, 0xf68 on the X-S10); the second table's
 * address is the located icon_last_table, which the expected movw/movt words name. Only
 * instruction words change; xpp_icon_table's head, that record restated, is head.py's build
 * output. Every name below is a located row of the body's facts.json; the build refuses while
 * one is missing, and the builder checks every expected word against the stock image. */
#include "x70mod.h"
#include "xpp_icons_xp4_target.generated.h"

    .syntax unified
    .arm

    .equ STOCK_BOUND, XPP_ICONS_XP4_ICON_STOCK_BOUND   /* the getters' and callers' bound, and the last stock icon */
    .equ RECORD, 12

    .global __xpp_icon_record_size, __xpp_icon_id_base
    .set __xpp_icon_record_size, RECORD
    .set __xpp_icon_id_base, 0xff000000 + STOCK_BOUND + 1

    .equ AL, 0xe
#define MOVW(cond, rd, imm) (((cond) << 28) | (0x30 << 20) | (((imm) >> 12) << 16) | ((rd) << 12) | ((imm) & 0xfff))

/* movw rN, #STOCK_BOUND -> movw rN, #last (STOCK_BOUND + the mod icons on the card). */
.macro bound site, rd
    .pushsection .x70mod.strings, "a"
.Lbound\@:
    .asciz "\site bound"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \site
    movw r\rd, #:lower16:(__xpp_icons_count + STOCK_BOUND)
    .word MOVW(AL, \rd, STOCK_BOUND), .Lbound\@
    .popsection
.endm

/* The X-T3's getter layout: +0x0c the bound, +0x28/+0x2c movwhi/movthi rT of the second table
 * (icon_last_table), rT r1 in icon_width and r2 in the others. */
.macro getter fn, rt
    bound \fn + 0x0c, 2
    .pushsection .x70mod.strings, "a"
.Llow\@:
    .asciz "\fn low"
.Lhigh\@:
    .asciz "\fn high"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \fn + 0x28
    movwhi r\rt, #:lower16:xpp_icon_table
    movwhi r\rt, #:lower16:icon_last_table
    .word .Llow\@
    .word X70MOD_KIND_WORD, \fn + 0x2c
    movthi r\rt, #:upper16:xpp_icon_table
    movthi r\rt, #:upper16:icon_last_table
    .word .Lhigh\@
    .popsection
.endm

    getter icon_width, 1
    getter icon_height, 2
    getter icon_kind, 2
    getter icon_data, 2

/* The ten UILIB callers that test an id against the bound before a getter, under the names the
 * site locator publishes for X-T3 5.11's sites (xp4_sibling_units.neutral_name). */
    bound icon_id_bound_xt3_511_33b11fc, 3
    bound icon_id_bound_xt3_511_33b2d80, 3
    bound icon_id_bound_xt3_511_33b30bc, 3
    bound icon_id_bound_xt3_511_33b3320, 3
    bound icon_id_bound_xt3_511_33b3a78, 3
    bound icon_id_bound_xt3_511_36cbe00, 3
    bound icon_id_bound_xt3_511_36cbe7c, 3
    bound icon_id_bound_xt3_511_36d09b4, 2
    bound icon_id_bound_xt3_511_36d0e7c, 3
    bound icon_id_bound_xt3_511_36d0f68, 3
