#include "x70mod.h"
.syntax unified
.arm
/* Verified original entry words are PUSH {r4,r5,fp,lr}. Stock trace and
 * stores execute unchanged after the effective-input policy. */
.macro raw_highlight_setter stock, original, replacement
.section .text.\original,"ax"
.global \original
.type \original,%function
\original:
    push {r4,r5,fp,lr}
    b \stock+4
.size \original, .-\original
fm_hook_insn \stock, \replacement, 0xe92d4830
.endm
raw_highlight_setter ui_input_set_drange, raw_highlight_stock_drange, raw_highlight_set_drange
raw_highlight_setter ui_input_set_iso, raw_highlight_stock_iso, raw_highlight_set_iso
raw_highlight_setter ui_input_set_photometry, raw_highlight_stock_photometry, raw_highlight_set_photometry
raw_highlight_setter ui_input_set_ccd_raw, raw_highlight_stock_ccd_raw, raw_highlight_set_ccd_raw
