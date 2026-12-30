/* Word patches that let stock code draw the mod icons on the X-T30 2.01 (xpp_icons.h,
 * README.md), and the head of the icon table.
 *
 * The X-T30's four icon getters (UILIB overlay5b) are the X-T3's (xt3-511/icons.S) with other
 * numbers, but they test the index with `cmp r3, #0xcf0` rather than a movw: an id 0xff000000 + n
 * is an icon for n <= 0xcef, n <= 0xce4 reads the main table (icon_table 0x1ea37c) and
 * 0xce5..0xcef a second table (icon_last_table 0x684338): the stock 0xce5 record (20x24 GVFF at
 * icon_last_gvff 0x6843c8), then ten zero records. Only instruction words change: the cmp bound
 * and the second table's base. The bound has no link-time count (a data-processing immediate
 * cannot hold one), so it reserves sixteen card ids (0xcf0..0xcff, __xpp_icon_id_base): the
 * link zero-pads a shorter table and refuses more than __xpp_icon_max_count (16) records. No mod
 * code runs, and every stock icon id resolves as before. Contract verified against the X-T30 2.01
 * overlay5b bytes (tools/bringup/locators/xt30_201_mod_symbols.py). */
#include "x70mod.h"

    .syntax unified
    .arm

    .equ STOCK_LAST, 0xce5          /* the last stock icon with artwork */
    .equ STOCK_BOUND, 0xcef         /* the getters' and callers' last accepted index */
    .equ CARD_BOUND, 0xd00          /* cmp bound: sixteen card ids (0xcf0..0xcff) */
    .equ RECORD, 12

/* What the link needs to give each XPP_ICON its id (decomp/tools/mod_sd_card_a7.py): the
 * records the mods declare follow the head below, ids 0xcf0 on. The link reserves exactly
 * __xpp_icon_max_count records after the head (zero padding a short table so a getter never
 * reads past it) and refuses the link when more records are collected. */
    .global __xpp_icon_record_size, __xpp_icon_id_base, __xpp_icon_max_count
    .set __xpp_icon_record_size, RECORD
    .set __xpp_icon_id_base, 0xff000000 + STOCK_BOUND + 1
    .set __xpp_icon_max_count, CARD_BOUND - STOCK_BOUND - 1   /* 16 */

/* xpp_icon_table's head, the stock second table restated: the 0xce5 record and zero records
 * for 0xce6..0xcef. The link places it directly before the collected records. */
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

/* cmp r3, #0xcf0 -> cmp r3, #0xd00: the last index a reader accepts. The record's value is the
 * new instruction, written as its word because 0xd00 has two valid data-processing encodings
 * and the assembler picks the one that differs from the reviewed 0xe3530ed0; the following word
 * is the stock word the builder checks before writing. */
.macro bound site
    .pushsection .x70mod.strings, "a"
.Lbound\@:
    .asciz "\site bound"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \site
    .word 0xE3530ED0                /* cmp r3, #0xd00 */
    .word 0xE3530ECF, .Lbound\@     /* cmp r3, #0xcf0 */
    .popsection
.endm

/* The four getters share one layout:
 *   +0x0c cmp r3, #0xcf0            bound
 *   +0x24 movwhi rT, #0x4338        second table, low half
 *   +0x28 movthi rT, #0x68          second table, high half
 * rT is r1 in icon_width and r2 in the others. The base words are records whose value is an
 * A32 instruction: the link resolves its movw/movt relocation to xpp_icon_table's address. */
.macro getter fn, rt
    bound \fn + 0x0c
    .pushsection .x70mod.strings, "a"
.Llow\@:
    .asciz "\fn low"
.Lhigh\@:
    .asciz "\fn high"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \fn + 0x24
    movwhi r\rt, #:lower16:xpp_icon_table
    .word MOVW(HI, \rt, 0x4338), .Llow\@
    .word X70MOD_KIND_WORD, \fn + 0x28
    movthi r\rt, #:upper16:xpp_icon_table
    .word MOVT(HI, \rt, 0x68), .Lhigh\@
    .popsection
.endm

    getter icon_width, 1
    getter icon_height, 2
    getter icon_kind, 2
    getter icon_data, 2

/* The ten UILIB callers that test the index against the bound before a getter, under the names
 * the X-T30 target publishes for the X-T3 5.11 reference sites. */
    bound icon_id_bound_33b11fc
    bound icon_id_bound_33b2d80
    bound icon_id_bound_33b30bc
    bound icon_id_bound_33b3320
    bound icon_id_bound_33b3a78
    bound icon_id_bound_36cbe00
    bound icon_id_bound_36cbe7c
    bound icon_id_bound_36d09b4
    bound icon_id_bound_36d0e7c
    bound icon_id_bound_36d0f68
