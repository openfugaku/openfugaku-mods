#include "x70mod.h"
.syntax unified
.arm

/* X-Processor Pro: lib/menu owns the selected target's verified drawing entry.
 * Its optional chain continuation forwards unhandled objects through these filters.
 * Replay the displaced PUSH and resume the stock body; no second entry hook. */
.section .text.FM_StockDisplay_stock,"ax"
.global FM_StockDisplay_stock
.type FM_StockDisplay_stock,%function
FM_StockDisplay_stock:
    push {r4-r10,r11,lr}
    b osd_line_object_draw + 4
.size FM_StockDisplay_stock, .-FM_StockDisplay_stock

/* The filter table's last slot: past every filter, the stock draw. */
.section .x70mod.stock_display_filters.999.stock,"a"
.balign 4
.word FM_StockDisplay_stock
.previous
