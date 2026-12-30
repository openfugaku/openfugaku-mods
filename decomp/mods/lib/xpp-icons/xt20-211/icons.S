/* Word patches that let stock code draw the mod icons (xpp_icons.h, README.md),
 * and the head of the icon table.
 *
 * Only instruction words change: a bound and a table base. No mod code runs,
 * and every stock icon ID resolves as before. */
#include "x70mod.h"

    .syntax unified
    .arm

/* A target header overrides the X-T20 values where its icon table differs. */
#ifndef XPP_ICON_STOCK_LAST_ID
#define XPP_ICON_STOCK_LAST_ID 0xadc    /* X-T20 ICO_UNKNOWN2 */
#endif
#ifndef XPP_ICON_TABLE2
#define XPP_ICON_TABLE2 0x552408        /* X-T20 one-record table of the last icon */
#endif
    .equ STOCK_LAST, XPP_ICON_STOCK_LAST_ID   /* XPP_ICON_STOCK_LAST */
    .equ RECORD, 12

/* What the link needs to give each XPP_ICON its ID (tools/sd_boot/xpp_mods.py):
 * the records the mods declare follow the head below, IDs 0xae0 on. */
    .global __xpp_icon_record_size, __xpp_icon_id_base
    .set __xpp_icon_record_size, RECORD
    .set __xpp_icon_id_base, 0xff000000 + STOCK_LAST + 4

/* xpp_icon_table's head: the stock 0xadc record (20x24 GVFF at icon_last_gvff,
 * a target symbol) and zero records for 0xadd..0xadf. The link places it
 * directly before the collected records. */
    .section .xpp.icons_head, "a"
    .balign 4
    .global xpp_icon_table
xpp_icon_table:
    .hword 20, 24
    .word 1, icon_last_gvff
    .space 3 * RECORD

/* A32 movw/movt words: cond, register and 16-bit immediate. */
    .equ AL, 0xe
    .equ HI, 0x8
#define MOVW(cond, rd, imm) (((cond) << 28) | (0x30 << 20) | (((imm) >> 12) << 16) | ((rd) << 12) | ((imm) & 0xfff))
#define MOVT(cond, rd, imm) (((cond) << 28) | (0x34 << 20) | (((imm) >> 12) << 16) | ((rd) << 12) | ((imm) & 0xfff))

/* movw rN, #STOCK_LAST -> movw rN, #last: the last icon index a reader accepts,
 * 0xadf + the number of mod icons (__xpp_icons_count, from the link). Like the
 * table base below, the record's value is an instruction the link relocates. */
.macro bound site, rd
    .pushsection .x70mod.strings, "a"
.Lbound\@:
    .asciz "\site bound"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
    .word X70MOD_KIND_WORD, \site
    movw r\rd, #:lower16:(__xpp_icons_count + STOCK_LAST + 3)
    .word MOVW(AL, \rd, STOCK_LAST), .Lbound\@
    .popsection
.endm

/* The four getters (width, height, kind, data) share one layout:
 *   +0x0c movw r2, #0xadc         bound
 *   +0x28 movwhi r2, #0x2408      second table, low half
 *   +0x2c movthi r2, #0x55        second table, high half
 * The base words are records whose value is an A32 instruction: the link
 * resolves its movw/movt relocation to xpp_icon_table's address. */
.macro getter fn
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
    movwhi r2, #:lower16:xpp_icon_table
    .word MOVW(HI, 2, (XPP_ICON_TABLE2 & 0xffff)), .Llow\@
    .word X70MOD_KIND_WORD, \fn + 0x2c
    movthi r2, #:upper16:xpp_icon_table
    .word MOVT(HI, 2, (XPP_ICON_TABLE2 >> 16)), .Lhigh\@
    .popsection
.endm

    getter icon_width
    getter icon_height
    getter icon_kind
    getter icon_data

/* Callers that test the index before calling a getter (movw r3, #0xadc). */
    bound icon_draw_a + 0x110, 3
    bound icon_draw_b + 0x130, 3
    bound icon_draw_c + 0x80, 3
    bound icon_draw_d + 0x90, 3
    bound icon_draw_e + 0x124, 3
    bound resource_kind + 0x34, 3
    bound resource_data + 0x68, 3
    bound resource_class + 0x3c, 3
    bound resource_size + 0x104, 3
    bound resource_widths + 0xcc, 3
