/* Word patches that let stock code draw the mod icons on the X-T3 5.11 (xpp_icons.h,
 * README.md), and the head of the icon table.
 *
 * The X-T3's four icon getters (UILIB overlay arena) are the X-T20's with other numbers: an id
 * 0xff000000 + n is an icon for n <= 0xce6, n <= 0xcdb reads the main table (icon_table) and
 * 0xcdc..0xce6 a second table (icon_last_table): the stock 0xcdc record (20x24 GVFF at
 * icon_last_gvff), then ten zero records. Only instruction words change: the bound and the
 * second table's base. No mod code runs, and every stock icon id resolves as before. */
#include "x70mod.h"

    .syntax unified
    .arm

    .equ STOCK_LAST, 0xcdc          /* the last stock icon with artwork */
    .equ STOCK_BOUND, 0xce6         /* the getters' and callers' bound */
    .equ RECORD, 12

/* What the link needs to give each XPP_ICON its id (decomp/tools/mod_sd_card_a7.py): the
 * records the mods declare follow the head below, ids 0xce7 on. */
    .global __xpp_icon_record_size, __xpp_icon_id_base
    .set __xpp_icon_record_size, RECORD
    .set __xpp_icon_id_base, 0xff000000 + STOCK_BOUND + 1

/* xpp_icon_table's head, the stock second table restated: the 0xcdc record and zero records
 * for 0xcdd..0xce6. The link places it directly before the collected records. */
    .section .xpp.icons_head, "a"
    .balign 4
    .global xpp_icon_table
xpp_icon_table:
    .hword 20, 24
    .word 1, icon_last_gvff
    .space (STOCK_BOUND - STOCK_LAST) * RECORD

/* A32 movw/movt words: cond, register and 16-bit immediate. */
    .equ AL, 0xe
    .equ HI, 0x8
#define MOVW(cond, rd, imm) (((cond) << 28) | (0x30 << 20) | (((imm) >> 12) << 16) | ((rd) << 12) | ((imm) & 0xfff))
#define MOVT(cond, rd, imm) (((cond) << 28) | (0x34 << 20) | (((imm) >> 12) << 16) | ((rd) << 12) | ((imm) & 0xfff))

/* movw rN, #STOCK_BOUND -> movw rN, #last: the last icon index a reader accepts,
 * STOCK_BOUND + the number of mod icons on the card (__xpp_icons_count, from the link; the
 * head is not counted). The record's value is an instruction the link relocates. */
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

/* The four getters share one layout:
 *   +0x0c movw r2, #0xce6           bound
 *   +0x28 movwhi rT, #0x2570        second table, low half
 *   +0x2c movthi rT, #0x6a          second table, high half
 * rT is r1 in icon_width and r2 in the others. The base words are records whose value is an
 * A32 instruction: the link resolves its movw/movt relocation to xpp_icon_table's address. */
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
    .word MOVW(HI, \rt, 0x2570), .Llow\@
    .word X70MOD_KIND_WORD, \fn + 0x2c
    movthi r\rt, #:upper16:xpp_icon_table
    .word MOVT(HI, \rt, 0x6a), .Lhigh\@
    .popsection
.endm

    getter icon_width, 1
    getter icon_height, 2
    getter icon_kind, 2
    getter icon_data, 2

/* UILIB callers that test the id against the bound before calling a getter (the text and
 * icon widgets' measure and draw, the kind and size helpers, the line count). */
    bound icon_id_bound_33b11fc, 3
    bound icon_id_bound_33b2d80, 3
    bound icon_id_bound_33b30bc, 3
    bound icon_id_bound_33b3320, 3
    bound icon_id_bound_33b3a78, 3
    bound icon_id_bound_36cbe00, 3
    bound icon_id_bound_36cbe7c, 3
    bound icon_id_bound_36d09b4, 2
    bound icon_id_bound_36d0e7c, 3
    bound icon_id_bound_36d0f68, 3
