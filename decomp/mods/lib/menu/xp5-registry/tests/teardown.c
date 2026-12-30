/* TEARDOWN with the menu hooks live and a resource that is busy on the first attempt, as ROLLBACK runs it:
 * nothing is undone while the menu shows a mod's page, and a menu opened between two attempts finds stock's
 * pages only. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "fm_menu_stock.h"
#include "position_blocks.h"
#include "x70_lifetime.h"

#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define SYMBOL(name) TEXT(__USER_LABEL_PREFIX__) name
__asm__(".data\n.balign 16\n.globl " SYMBOL("__x70mod_region_start") "\n" SYMBOL("__x70mod_region_start") ":\n"
        ".space 256\n.globl " SYMBOL("__x70mod_region_end") "\n" SYMBOL("__x70mod_region_end") ":\n.space 16\n");
extern unsigned char __x70mod_region_start[], __x70mod_region_end[];

enum { INDEX = 7 };
_Alignas(16) unsigned char position_blocks[COPIES][BLOCK_BYTES];
struct fm_menu_node *volatile menu_cursor;
static struct fm_menu_node stock_page;
const struct menu_registry_row {
    int index;
    int reserved;
    struct fm_menu_node *node;
} menu_registry[] = {{INDEX, 0, &stock_page}, {0}};
static unsigned int configurations;
static int busy = 1, shown, captions_undone;

/* registry.c: what cursor.S calls with the node stock is about to store. */
struct fm_menu_node *FM_MenuStock_mapCursor(struct fm_menu_node *node);
struct fm_menu_node *menu_registry_lookup(int index);

void menu_submit_action(int action, int reason)
{
    (void)action;
    (void)reason;
}

int FM_MenuStock_configure(void)
{
    ++configurations;
    return 0;
}

static struct fm_menu_node *mod_page(void)
{
    return (struct fm_menu_node *)__x70mod_region_start;
}

static struct fm_menu_node *map(struct fm_menu_node *node, const struct fm_menu_node *active)
{
    (void)active;
    return node == &stock_page ? mod_page() : node;
}

static struct fm_menu_node *cursor(struct fm_menu_node *node)
{
    return map(node, 0);
}

static int stop(void *context)
{
    (void)context;
    return busy ? X70_LIFETIME_BUSY : 0;
}

/* Held after the menu position and so undone before it: stock faults on a shown row whose caption is gone. */
static int undo_captions(void *context)
{
    (void)context;
    assert(!shown);
    captions_undone = 1;
    return 0;
}

/* Stock opens its menu on the page the registry and the cursor hook give, and closes it. */
static struct fm_menu_node *visit(int open)
{
    struct fm_menu_node *node = FM_MenuStock_mapCursor(menu_registry_lookup(INDEX));
    const uint32_t word = open != 0;
    shown = open && node == mod_page();
    memcpy(position_blocks[0], &node, sizeof node);
    memcpy(position_blocks[0] + MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET, &word, sizeof word);
    return node;
}

int main(void)
{
    static const struct FM_MenuStockExtension extension = {.map = map, .cursor = cursor};
    struct fm_menu_node *left;
    assert(FM_MenuStock_extend(&extension));
    assert(visit(1) == mod_page() && configurations == 1);
    assert(x70_lifetime_hold(undo_captions, 0) > 0 && x70_lifetime_hold(stop, 0) > 0);

    /* Open on the page: everything stays, twice over, and the open menu keeps its nodes. */
    assert(x70_lifetime_teardown(0) == 4 && x70_lifetime_teardown(0) == 4 && !captions_undone);
    assert(visit(0) == mod_page() && FM_MenuStock_configured);

    /* Closed: the position goes to stock while the other resource is busy. */
    assert(x70_lifetime_teardown(0) == 1 && captions_undone);
    assert(!FM_MenuStock_configured);
    assert(visit(1) == &stock_page && visit(0) == &stock_page);
    assert(!FM_MenuStock_extend(&extension) && FM_MenuStock_configureWith(FM_MenuStock_configure) == -1);
    assert(configurations == 1);

    busy = 0;
    assert(x70_lifetime_teardown(0) == 0 && x70_lifetime_teardown(1) == 0);
    memcpy(&left, position_blocks[0], sizeof left);
    assert(left == &stock_page);
    return 0;
}
