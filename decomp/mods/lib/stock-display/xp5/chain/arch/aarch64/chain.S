/* The filter chain, without a stack frame of its own (the continuation is the
 * address of the next filter's slot, as on the other generations; see
 * camera/arch/arm32/chain.S). Every continue is a tail jump through x16, so
 * the stock draw returns straight to the caller of the hooked widget draw.
 * x0 (the record) passes through; x1 is the continuation. The widget draw
 * takes only x0, and x16 is free at a function entry. */
.section .text.FM_StockDisplay_next, "ax", %progbits
.balign 4
.global FM_StockDisplay_next
.type FM_StockDisplay_next, %function
/* void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next) */
FM_StockDisplay_next:
    ldr x16, [x1], #8
    br x16
.size FM_StockDisplay_next, . - FM_StockDisplay_next

.section .text.FM_StockDisplay_draw, "ax", %progbits
.balign 4
.global FM_StockDisplay_draw
.type FM_StockDisplay_draw, %function
/* void FM_StockDisplay_draw(void *packet): the widget draw entry hook and
 * nested draws. */
FM_StockDisplay_draw:
    adrp x1, __x70_stock_display_filters_start
    add x1, x1, :lo12:__x70_stock_display_filters_start
    b FM_StockDisplay_next
.size FM_StockDisplay_draw, . - FM_StockDisplay_draw
