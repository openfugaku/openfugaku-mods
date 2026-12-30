/* TEARDOWN takes a mod's pages out of stock's menu position and its copies. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "position.h"
#include "position_blocks.h"
#include "x70_lifetime.h"

#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define SYMBOL(name) TEXT(__USER_LABEL_PREFIX__) name
__asm__(".data\n.balign 16\n.globl " SYMBOL("__x70mod_region_start") "\n" SYMBOL("__x70mod_region_start") ":\n"
        ".space 256\n.globl " SYMBOL("__x70mod_region_end") "\n" SYMBOL("__x70mod_region_end") ":\n.space 16\n");
extern unsigned char __x70mod_region_start[], __x70mod_region_end[];

_Alignas(16) unsigned char position_blocks[COPIES][BLOCK_BYTES];
static unsigned char stock_page[64];
static x70_lifetime_stop stop;
static struct x70_lifetime_drain *drain;
static int refuse_drain, holds, answer = 1;
static int closed, configuration_running, opens_meanwhile;

static void put(unsigned int block, unsigned int offset, uint64_t value);

int FM_MenuStock_close(void)
{
    if (configuration_running)
        return 0;
    closed = 1;
    if (opens_meanwhile)
        put(0, MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, 1);
    return 1;
}

void FM_MenuStock_reopen(void)
{
    assert(closed);
    closed = 0;
}

int x70_lifetime_drain_register(struct x70_lifetime_drain *entry)
{
    assert(!drain);
    if (refuse_drain)
        return -22;
    drain = entry;
    return 0;
}

int x70_lifetime_hold(x70_lifetime_stop callback, void *context)
{
    assert(!context);
    ++holds;
    stop = callback;
    return answer;
}

static void put(unsigned int block, unsigned int offset, uint64_t value)
{
    memcpy(position_blocks[block] + offset, &value, sizeof value);
}

/* Stock's position two levels down: rows, pages and the remembered rows between are all set. */
static void walk(unsigned int block, const void *page, const void *above)
{
    memset(position_blocks[block], 0x11, BLOCK_BYTES);
    memset(position_blocks[block] + MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET, 0,
           BLOCK_BYTES - MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET);
    put(block, 0, (uintptr_t)page);
    put(block, MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET, 2);
    put(block, POSITION_PAGES, (uintptr_t)stock_page);
    put(block, POSITION_PAGES + 8, (uintptr_t)above);
}

int main(void)
{
    unsigned char before[BLOCK_BYTES];
    const unsigned int rows = MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET - 3 * 16;

    refuse_drain = 1;
    assert(!FM_MenuPosition_hold() && !holds);
    refuse_drain = 0;
    answer = -28;
    assert(!FM_MenuPosition_hold());
    answer = 1;
    assert(FM_MenuPosition_hold() && FM_MenuPosition_hold() && holds == 2);

    /* Open on the image's page: the image stays, and so does the position. */
    walk(0, __x70mod_region_start, stock_page);
    walk(1, stock_page, __x70mod_region_end - 8);
    put(0, MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, 1);
    memcpy(before, position_blocks[0], sizeof before);
    assert(drain->drain(0) == X70_LIFETIME_BUSY && stop(0) == X70_LIFETIME_BUSY);
    assert(!closed && !memcmp(before, position_blocks[0], sizeof before));

    /* A configuration under way, and a menu opened on the page while the registry closes: later. */
    put(0, MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, 0);
    configuration_running = 1;
    assert(drain->drain(0) == X70_LIFETIME_BUSY && !closed);
    configuration_running = 0;
    opens_meanwhile = 1;
    assert(drain->drain(0) == X70_LIFETIME_BUSY && !closed && !memcmp(before, position_blocks[0], sizeof before));
    opens_meanwhile = 0;

    /* Closed, once: the position changes with the undo, not with the drain. An open word in a copy holds nothing up. */
    put(0, MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, 0);
    put(1, MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, 1);
    memcpy(before, position_blocks[0], sizeof before);
    assert(!drain->drain(0) && closed && !memcmp(before, position_blocks[0], sizeof before));
    configuration_running = 1;
    assert(!drain->drain(0));

    /* The closed position on the image's page goes; the rows stock remembers by page stay. The menu stock put aside
     * in the copy is still open there, on its own page: only the image's page above it goes. */
    memcpy(before, position_blocks[1], sizeof before);
    memset(before + POSITION_PAGES + 8, 0, 8);
    assert(!stop(0));
    for (unsigned int at = 0; at < BLOCK_BYTES; ++at)
        assert(position_blocks[0][at] == (at < 0x20 || at >= rows ? 0 : 0x11));
    assert(!memcmp(before, position_blocks[1], sizeof before));

    /* A copy left open on the image's page by a menu that closed since: what stock would read back is a closed
     * menu, never an open one without a page. */
    walk(1, __x70mod_region_start, stock_page);
    put(1, MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, 1);
    assert(!stop(0));
    for (unsigned int at = 0; at < BLOCK_BYTES; ++at)
        assert(position_blocks[1][at] == (at < 0x20 || at >= rows ? 0 : 0x11));

    /* Nothing of the image's: no byte changes. One past the image is stock's. */
    walk(0, stock_page, __x70mod_region_end);
    memcpy(before, position_blocks[0], sizeof before);
    assert(!stop(0) && !memcmp(before, position_blocks[0], sizeof before));
    return 0;
}
