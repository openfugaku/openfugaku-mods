/* The hook that keeps pictures on top (FM_StockDisplayImagePlace.on_top),
 * a part of its own so that only a build that shows such pictures changes
 * stock's composing task. The site (STOCK_COMPOSE_LOCK_SITE)
 * is the composing routine's call of the display task's lock, its first
 * call, on the task that composes; its word (STOCK_COMPOSE_LOCK_WORD) is
 * that `bl`. The thunk calls FM_StockDisplayXp5_imagesComposing instead,
 * which takes the same lock and then orders the pictures, and resumes after
 * the site. At a call the caller-saved registers and the link register are
 * dead, and x19..x28 pass through the C routine untouched. The lock's
 * result is not read by stock. */
#include "x70mod.h"
#include "stock_display_xp5_image_order_target.generated.h"

const unsigned long FM_StockDisplayXp5_composeResume = STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_COMPOSE_LOCK_SITE + 4;

void FM_StockDisplayXp5_imagesComposing(void);

void FM_StockDisplayXp5_composeLock(void);
__asm__(
    ".section .text.FM_StockDisplayXp5_composeLock, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_StockDisplayXp5_composeLock\n"
    ".type FM_StockDisplayXp5_composeLock, %function\n"
    "FM_StockDisplayXp5_composeLock:\n"
    "    bl FM_StockDisplayXp5_imagesComposing\n"
    "    adrp x16, FM_StockDisplayXp5_composeResume\n"
    "    ldr x16, [x16, :lo12:FM_StockDisplayXp5_composeResume]\n"
    "    br x16\n"
    ".size FM_StockDisplayXp5_composeLock, . - FM_StockDisplayXp5_composeLock\n");

FM_HOOK_INSN(STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_COMPOSE_LOCK_SITE, FM_StockDisplayXp5_composeLock,
              STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_COMPOSE_LOCK_WORD);
