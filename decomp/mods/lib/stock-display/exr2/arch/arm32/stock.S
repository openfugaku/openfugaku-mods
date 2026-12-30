#include "x70mod.h"
.syntax unified
.arm

/* Replay the byte-verified stock prologue once, after every adapter. */
.section .text.FM_StockDisplay_stock,"ax"
.global FM_StockDisplay_stock
.type FM_StockDisplay_stock,%function
FM_StockDisplay_stock:
    push {r4-r10,r11,lr}
    b overlay_draw_canvas_packet + 4
.size FM_StockDisplay_stock, .-FM_StockDisplay_stock

/* The filter table's last slot: past every filter, the stock draw. */
.section .x70mod.stock_display_filters.999.stock,"a"
.balign 4
.word FM_StockDisplay_stock
.previous
fm_hook_insn overlay_draw_canvas_packet, FM_StockDisplay_draw, 0xe92d4ff0
