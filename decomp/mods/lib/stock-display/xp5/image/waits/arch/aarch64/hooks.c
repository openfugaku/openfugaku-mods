/* The four thunks that count the sleeps of stock's waits for its composing
 * flag (../../waits.c). Each site is the `bl` of the kernel's task delay
 * inside one of the four loops, its argument (three ticks) already in w0;
 * its word is that `bl`. The thunk adds one to the count, makes stock's
 * call with the argument untouched and resumes after the site. At a call
 * x16, x17 and the link register are dead (every one of the four routines
 * saved its own link register on entry), and the delay's result is not
 * read by any of the loops. The count is a plain word: two tasks adding at
 * once may add one instead of two, and one is enough to be seen. */
#include "x70mod.h"
#include "stock_display_xp5_image_waits_target.generated.h"

#define T(field) STOCK_DISPLAY_XP5_IMAGE_WAITS_##field
#define BL_TARGET(site, word) \
    ((unsigned long)(site) + (unsigned long)(((long)((word) & 0x03ffffffu) ^ 0x02000000l) - 0x02000000l) * 4ul)
#define IS_DELAY(site, word) \
    (((word) & 0xfc000000u) == 0x94000000u && BL_TARGET(site, word) == (unsigned long)T(STOCK_TASK_DELAY))
_Static_assert(IS_DELAY(T(STOCK_COMPOSE_WAIT_FLUSH_SITE), T(STOCK_COMPOSE_WAIT_FLUSH_WORD)),
               "the request's wait calls the task delay");
_Static_assert(IS_DELAY(T(STOCK_COMPOSE_WAIT_ITEM_SITE), T(STOCK_COMPOSE_WAIT_ITEM_WORD)),
               "the item wait calls the task delay");
_Static_assert(IS_DELAY(T(STOCK_COMPOSE_WAIT_REQUEST_SITE), T(STOCK_COMPOSE_WAIT_REQUEST_WORD)),
               "the main image's request calls the task delay");
_Static_assert(IS_DELAY(T(STOCK_COMPOSE_WAIT_END_SITE), T(STOCK_COMPOSE_WAIT_END_WORD)),
               "the main image's display end calls the task delay");

extern volatile unsigned int FM_StockDisplayXp5_busyWaits;
const unsigned long FM_StockDisplayXp5_waitDelay = T(STOCK_TASK_DELAY);

#define WAIT_THUNK(name, site) \
    const unsigned long FM_StockDisplayXp5_##name##Resume = (site) + 4; \
    void FM_StockDisplayXp5_##name(void); \
    __asm__( \
        ".section .text.FM_StockDisplayXp5_" #name ", \"ax\", %progbits\n" \
        ".balign 4\n" \
        ".global FM_StockDisplayXp5_" #name "\n" \
        ".type FM_StockDisplayXp5_" #name ", %function\n" \
        "FM_StockDisplayXp5_" #name ":\n" \
        "    adrp x16, FM_StockDisplayXp5_busyWaits\n" \
        "    ldr w17, [x16, :lo12:FM_StockDisplayXp5_busyWaits]\n" \
        "    add w17, w17, #1\n" \
        "    str w17, [x16, :lo12:FM_StockDisplayXp5_busyWaits]\n" \
        "    adrp x16, FM_StockDisplayXp5_waitDelay\n" \
        "    ldr x16, [x16, :lo12:FM_StockDisplayXp5_waitDelay]\n" \
        "    blr x16\n" \
        "    adrp x16, FM_StockDisplayXp5_" #name "Resume\n" \
        "    ldr x16, [x16, :lo12:FM_StockDisplayXp5_" #name "Resume]\n" \
        "    br x16\n" \
        ".size FM_StockDisplayXp5_" #name ", . - FM_StockDisplayXp5_" #name "\n")

WAIT_THUNK(waitFlush, T(STOCK_COMPOSE_WAIT_FLUSH_SITE));
WAIT_THUNK(waitItem, T(STOCK_COMPOSE_WAIT_ITEM_SITE));
WAIT_THUNK(waitRequest, T(STOCK_COMPOSE_WAIT_REQUEST_SITE));
WAIT_THUNK(waitEnd, T(STOCK_COMPOSE_WAIT_END_SITE));

FM_HOOK_INSN(T(STOCK_COMPOSE_WAIT_FLUSH_SITE), FM_StockDisplayXp5_waitFlush, T(STOCK_COMPOSE_WAIT_FLUSH_WORD));
FM_HOOK_INSN(T(STOCK_COMPOSE_WAIT_ITEM_SITE), FM_StockDisplayXp5_waitItem, T(STOCK_COMPOSE_WAIT_ITEM_WORD));
FM_HOOK_INSN(T(STOCK_COMPOSE_WAIT_REQUEST_SITE), FM_StockDisplayXp5_waitRequest,
              T(STOCK_COMPOSE_WAIT_REQUEST_WORD));
FM_HOOK_INSN(T(STOCK_COMPOSE_WAIT_END_SITE), FM_StockDisplayXp5_waitEnd, T(STOCK_COMPOSE_WAIT_END_WORD));
