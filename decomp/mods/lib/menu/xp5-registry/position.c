#include <stdint.h>

#include "position.h"
#include "x70_lifetime.h"
#include "menu_xp5_registry_target.generated.h"

extern const unsigned char __x70mod_region_start[], __x70mod_region_end[];

/* The block's layout (menu_cursor_change_level): the page, its row, the rows
 * of the levels, their count, a word, the pages of the levels, aligned as
 * pointers, and the word stock holds at 1 while its menu is open. */
enum {
    PAGE_WORDS = 0x20 / sizeof(uint32_t),
    DEPTH = MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET,
    PAGES = (DEPTH + 8 + 7) & ~7,
    OPEN = MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET,
    LEVELS = (OPEN - PAGES) / sizeof(uint64_t),
    ROWS = DEPTH - LEVELS * 16,
};

/* The live block first, then stock's saved copies. */
#define blocks MENU_XP5_REGISTRY_MENU_POSITION_BLOCKS

static volatile uint32_t *words(uintptr_t block, unsigned int offset)
{
    return (volatile uint32_t *)(block + offset);
}

static int owned(uintptr_t block, unsigned int offset)
{
    const uintptr_t page = *(volatile uint64_t *)(block + offset);
    return page >= (uintptr_t)__x70mod_region_start && page < (uintptr_t)__x70mod_region_end;
}

static int holds_page(uintptr_t block)
{
    unsigned int level;
    int found = owned(block, 0);
    for (level = 0; level < LEVELS; ++level)
        found |= owned(block, PAGES + level * sizeof(uint64_t));
    return found;
}

static void clear(volatile uint32_t *at, unsigned int count)
{
    while (count--)
        *at++ = 0;
}

static int open_on_page(void)
{
    return holds_page(blocks[0]) && *words(blocks[0], OPEN) == 1;
}

/* The drain: no page of the image is shown, and stock's menu can no longer reach one. */
static int leave(void *context)
{
    static int left;
    (void)context;
    if (left)
        return 0;
    if (open_on_page() || !FM_MenuStock_close())
        return X70_LIFETIME_BUSY;
    if (open_on_page()) {
        /* The menu opened on the page in between and still needs its nodes. */
        FM_MenuStock_reopen();
        return X70_LIFETIME_BUSY;
    }
    left = 1;
    return 0;
}

/* Take the image's pages out of one block; returns whether it held any. */
static int release(uintptr_t block)
{
    unsigned int level;
    if (!holds_page(block))
        return 0;
    if (owned(block, 0)) {
        /* The open word too: stock follows the page of an open menu unchecked. */
        clear(words(block, 0), PAGE_WORDS);
        clear(words(block, ROWS), (OPEN - ROWS) / sizeof(uint32_t) + 1);
    }
    /* From a level without a page, stock goes to the parent of the page below it: a stock node. */
    for (level = 0; level < LEVELS; ++level)
        if (owned(block, PAGES + level * sizeof(uint64_t)))
            *(volatile uint64_t *)(block + PAGES + level * sizeof(uint64_t)) = 0;
    return 1;
}

static int forget(void *context)
{
    unsigned int index;
    int held;
    if (leave(context))
        return X70_LIFETIME_BUSY;
    do {
        /* Again after a change: stock may have copied one block to another meanwhile. */
        held = 0;
        for (index = 0; index < MENU_XP5_REGISTRY_MENU_POSITION_BLOCKS_COUNT; ++index)
            held |= release(blocks[index]);
    } while (held);
    return 0;
}

int FM_MenuPosition_hold(void)
{
    static struct x70_lifetime_drain drain = {.drain = leave};
    static int handle, drained;
    if (!drained)
        drained = x70_lifetime_drain_register(&drain) == 0;
    if (drained && handle <= 0)
        handle = x70_lifetime_hold(forget, 0);
    return drained && handle > 0;
}
