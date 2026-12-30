/* Word patches that let stock code draw the mod icons on the X-Pro3 2.00 (xpp_icons.h,
 * README.md), and the head of the icon table. The X-T3 5.11 file with the X-Pro3's numbers.
 *
 * The X-Pro3's four icon getters (UILIB overlay arena, 0x3900a6c..0x3900bdc) are the X-T3's with
 * other numbers (same layout): an id 0xff000000 + n is an icon for n <= 0xd4a, n <= 0xd49 reads
 * the main table (icon_table 0x1eb498) and 0xd4a a second table (icon_last_table 0x6cb868) of one
 * record: the stock 0xd4a record (20x24, kind 1, GVFF at icon_last_gvff 0x6cb880), with no zero
 * records after it. The ten caller bound sites read movw #0xd4a. Only instruction words change:
 * the bound and the second table's base. No mod code runs, and every stock icon id resolves as
 * before. */
#include "x70mod.h"

    .syntax unified
    .arm

    .equ STOCK_LAST, 0xd4a          /* the last stock icon with artwork */
    .equ STOCK_BOUND, 0xd4a         /* the getters' and callers' bound */
    .equ RECORD, 12

/* What the link needs to give each XPP_ICON its id (decomp/tools/mod_sd_card_a7.py): the
 * records the mods declare follow the head below, ids 0xd4b on. */
    .global __xpp_icon_record_size, __xpp_icon_id_base
    .set __xpp_icon_record_size, RECORD
    .set __xpp_icon_id_base, 0xff000000 + STOCK_BOUND + 1

/* xpp_icon_table's head, the stock second table restated: its one record, 0xd4a (no zero
 * records follow it on this body). The link places it directly before the collected records. */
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
 *   +0x0c movw r2, #0xd4a           bound
 *   +0x28 movwhi rT, #0xb868        second table, low half
 *   +0x2c movthi rT, #0x6c          second table, high half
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
    .word MOVW(HI, \rt, 0xb868), .Llow\@
    .word X70MOD_KIND_WORD, \fn + 0x2c
    movthi r\rt, #:upper16:xpp_icon_table
    .word MOVT(HI, \rt, 0x6c), .Lhigh\@
    .popsection
.endm

    getter icon_width, 1
    getter icon_height, 2
    getter icon_kind, 2
    getter icon_data, 2

/* UILIB callers that test the id against the bound before calling a getter (the text and
 * icon widgets' measure and draw, the kind and size helpers, the line count). */
    bound icon_id_bound_3a52200, 3
    bound icon_id_bound_3a5404c, 3
    bound icon_id_bound_3a5438c, 3
    bound icon_id_bound_3a545f4, 3
    bound icon_id_bound_3a54d54, 3
    bound icon_id_bound_3da15d0, 3
    bound icon_id_bound_3da1658, 3
    bound icon_id_bound_3da615c, 2
    bound icon_id_bound_3da6640, 3
    bound icon_id_bound_3da6730, 3
