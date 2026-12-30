/* The widget draw entry hook and the stock draw behind the last filter.
 *
 * The hook replaces the first word of the stock widget draw, uilib_draw_widget
 * (STOCK_DISPLAY_XP5_STOCK_DRAW_WORD, `sub sp, sp, #imm`, which is
 * position independent) with a branch to FM_StockDisplay_draw. The table's
 * last slot, FM_StockDisplay_stock, replays that word and resumes at the
 * second word through x16, which stock does not set at its entry. */
#include "x70mod.h"
#include "fm_stock_display_xp5_chain.h"
#include "stock_display_xp5_target.generated.h"

#define STRING_(value) #value
#define STRING(value) STRING_(value)

void uilib_draw_widget(const void *widget);

const unsigned long FM_StockDisplayXp5_resume = (unsigned long)&uilib_draw_widget + 4;

FM_HOOK_INSN((unsigned long)&uilib_draw_widget, FM_StockDisplay_draw, STOCK_DISPLAY_XP5_STOCK_DRAW_WORD);

__asm__(
    ".section .text.FM_StockDisplay_stock, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_StockDisplay_stock\n"
    ".type FM_StockDisplay_stock, %function\n"
    "FM_StockDisplay_stock:\n"
    "    .inst " STRING(STOCK_DISPLAY_XP5_STOCK_DRAW_WORD) "\n"
    "    adrp x16, FM_StockDisplayXp5_resume\n"
    "    ldr x16, [x16, :lo12:FM_StockDisplayXp5_resume]\n"
    "    br x16\n"
    ".size FM_StockDisplay_stock, . - FM_StockDisplay_stock\n"
    /* The filter table's last slot: past every filter, the stock draw. */
    ".section .x70mod.stock_display_filters.999.stock, \"a\"\n"
    ".balign 8\n"
    ".quad FM_StockDisplay_stock\n"
    ".previous\n");
