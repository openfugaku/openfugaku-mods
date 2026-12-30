/* X-Processor 4: stock's shooting display as UILIB parts.
 *
 * The UILIB draws a screen through uilib_screen_draw(screen, event), and every part of it through
 * uilib_part_draw(part) (tools/bringup/locators/xp4_ui_draw.py binds
 * both from the X-T3 5.11). A part is the 0x54-byte draw record the X-Processor Pro's OSD objects
 * also use: resource +0x04, kind +0x0c, x and y +0x10/+0x12, its group's offset +0x14/+0x16, width
 * and height +0x18/+0x1a, in a 640x480 layout.
 *
 * lib/menu's xp4/footer_hints.c owns the part draw's entry (a long branch: the card regions are out
 * of branch reach), as lib/menu owns osd_line_object_draw's on the X-Processor Pro: after its own
 * observation it continues into this chain (FM_StockDisplay_draw, a weak reference there) with the
 * caller's lr and the part in r0. The table's last slot, FM_StockDisplay_stock, replays both words
 * the entry hook displaced and resumes at the part draw + 8, so stock returns to the caller with
 * its own result and no frame of the chain stays on UILIB's stack. */
#include "x70mod.h"
#include "fm_hook.h"

#define STRING_(value) #value
#define STRING(value) STRING_(value)

extern char uilib_part_draw[];

__asm__(
    ".section .text.FM_StockDisplay_stock, \"ax\", %progbits\n"
    ".balign 4\n"
    ".arm\n"
    ".global FM_StockDisplay_stock\n"
    ".type FM_StockDisplay_stock, %function\n"
    "FM_StockDisplay_stock:\n"
    "    .word " STRING(FM_STOCK_WORD(uilib_part_draw)) "\n"
    "    .word " STRING(FM_STOCK_WORD_NEXT(uilib_part_draw)) "\n"
    "    ldr pc, [pc, #-4]\n"
    "    .word uilib_part_draw + 8\n"
    ".size FM_StockDisplay_stock, . - FM_StockDisplay_stock\n"
    /* The filter table's last slot: past every filter, the stock draw. */
    ".section .x70mod.stock_display_filters.999.stock, \"a\"\n"
    ".balign 4\n"
    ".word FM_StockDisplay_stock\n"
    ".previous\n");
_Static_assert(FM_ARM32_ENTRY_SUPPORTED(FM_STOCK_WORD(uilib_part_draw)) &&
               FM_ARM32_ENTRY_NEXT_SUPPORTED(FM_STOCK_WORD(uilib_part_draw), FM_STOCK_WORD_NEXT(uilib_part_draw)),
               "uilib_part_draw: its first two words must replay at another address");
