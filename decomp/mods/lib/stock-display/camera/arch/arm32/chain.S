#include "x70mod.h"
.syntax unified
.arm

/* The filter chain, without a stack frame of its own.
 *
 * A continuation (const struct FM_StockDisplayChain *) is the address of the next
 * filter's slot in the sorted filter table, __x70_stock_display_filters_start ..
 * __x70_stock_display_filters_end. Continuing loads that slot and jumps to the
 * filter with the following slot as its continuation. The last slot (order
 * 999) is the generation provider's stock draw, which takes none. Every
 * continue is a tail jump, so the chain adds
 * nothing to the stack between one filter and the next: only the filters'
 * own frames are live while the stock draw runs below them. UILIB (task
 * 0x21) draws every OSD canvas packet through here on a 4 KiB stack that
 * stock's task-stack guard checks (STABILITY-AUDIT-20261106 R2); the C
 * version kept a 16-byte link per filter plus 36 bytes of entry glue live.
 * The mod build compiles C at -O1, without sibling calls, hence assembly.
 * Each draw has its own cursor (the argument), so a nested draw restarts the
 * chain without altering an outer one. r0 (the packet) passes through. */

.section .text.FM_StockDisplay_next,"ax"
.global FM_StockDisplay_next
.type FM_StockDisplay_next,%function
/* void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next) */
FM_StockDisplay_next:
    ldr r2, [r1], #4
    bx r2
.size FM_StockDisplay_next, .-FM_StockDisplay_next
.ltorg

.section .text.FM_StockDisplay_draw,"ax"
.global FM_StockDisplay_draw
.type FM_StockDisplay_draw,%function
/* void FM_StockDisplay_draw(void *packet): the overlay_draw_canvas_packet
 * entry hook (the generation provider) and nested draws. */
FM_StockDisplay_draw:
    ldr r1, =__x70_stock_display_filters_start
    b FM_StockDisplay_next
.size FM_StockDisplay_draw, .-FM_StockDisplay_draw
.ltorg
