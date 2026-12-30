/* The update end hook. The site (STOCK_UPDATE_END_SITE) is the instruction
 * after the `blr` that calls the current screen's draw callback on the UILIB
 * task; its word (STOCK_UPDATE_END_WORD) loads through a register and is
 * position independent, so the thunk replays it and resumes after it. At the
 * return of a call the caller-saved registers are dead, the floating-point
 * ones included, and x19..x28 pass through the subscriber untouched. */
#include "x70mod.h"
#include "fm_stock_display_xp5_update.h"
#include "stock_display_xp5_update_target.generated.h"

#define STRING_(value) #value
#define STRING(value) STRING_(value)

const unsigned long FM_StockDisplayXp5_updateResume = STOCK_DISPLAY_XP5_UPDATE_STOCK_UPDATE_END_SITE + 4;

/* The build's one subscriber defines this (fm_stock_display.h). This is the
 * answer of a build without one: the hook then only replays the stock
 * instruction. */
__attribute__((weak)) void FM_StockDisplay_updateEnd(void) {}

static volatile uint32_t updates;

uint32_t FM_StockDisplayXp5_updates(void)
{
    return updates;
}

void FM_StockDisplayXp5_updateEnded(void)
{
    ++updates;
    FM_StockDisplay_updateEnd();
}

void FM_StockDisplayXp5_updateEnd(void);
__asm__(
    ".section .text.FM_StockDisplayXp5_updateEnd, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_StockDisplayXp5_updateEnd\n"
    ".type FM_StockDisplayXp5_updateEnd, %function\n"
    "FM_StockDisplayXp5_updateEnd:\n"
    "    bl FM_StockDisplayXp5_updateEnded\n"
    "    .inst " STRING(STOCK_DISPLAY_XP5_UPDATE_STOCK_UPDATE_END_WORD) "\n"
    "    adrp x16, FM_StockDisplayXp5_updateResume\n"
    "    ldr x16, [x16, :lo12:FM_StockDisplayXp5_updateResume]\n"
    "    br x16\n"
    ".size FM_StockDisplayXp5_updateEnd, . - FM_StockDisplayXp5_updateEnd\n");

FM_HOOK_INSN(STOCK_DISPLAY_XP5_UPDATE_STOCK_UPDATE_END_SITE, FM_StockDisplayXp5_updateEnd,
              STOCK_DISPLAY_XP5_UPDATE_STOCK_UPDATE_END_WORD);
