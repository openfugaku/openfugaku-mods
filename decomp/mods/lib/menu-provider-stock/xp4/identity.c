/* An X-Processor 4 body's stock pages and rows, and the engine's, as MY MENU names (fm_stock_names.h),
 * the body's stock occurrence functions (fm_menu_body.h).
 *
 * A stock table's id selects it in stock's table array and a row's key names it in its table, so
 * both last as long as the firmware: a page is "stock:t<table id>" and a row "stock:t<table id>k<row
 * key>", both decimal. A name resolves to the node the provider lists for that table or row: the
 * page, or the value or command the row is (a row that opens a page is a link to it, which MY MENU
 * follows). The tabs and stock's own MY MENU page are not pinned: the rail lists the tabs, and the
 * interface's MY MENU takes stock's place.
 *
 * A page or row of lib/menu/xpp's is "mod:<identity>", the declaration's own name
 * (xpp_menu_row_identity; a page is named by the row that opens it), as the X-T20's provider names
 * its mod rows: a row's key is the engine's numbering of the declarations in this build and a page
 * has no table id, so neither would name the same row on another card. A "stock:" name never names
 * one (a pin made so before mods had names no longer resolves). */
#include "fm_stock_menu_xp4.h"
#include "fm_stock_menu.h"
#include "fm_menu_body.h"
#include "fm_stock_names.h"
#include "xpp_menu_lists.h"
#include <stdint.h>

#define PREFIX "stock:t"
#define PREFIX_LENGTH (sizeof PREFIX - 1u)
#define MOD_PREFIX "mod:"
#define MOD_PREFIX_LENGTH (sizeof MOD_PREFIX - 1u)
#define MOD_NAME_BYTES 64u
#define DIGITS_LIMIT 9u /* a table id or key no larger than 999,999,999 */

extern const char *xpp_menu_row_identity(unsigned int key) __attribute__((weak));

/* `value` in decimal at `out`; returns the end. */
static char *put_number(char *out, unsigned int value)
{
    char digits[10];
    unsigned int count = 0;
    do digits[count++] = (char)('0' + value % 10u); while ((value /= 10u) && count < sizeof digits);
    while (count) *out++ = digits[--count];
    return out;
}

/* The decimal number at `*text`, moving past it; 0 when there is none or it is too long. */
static int take_number(const char **text, unsigned int *value)
{
    unsigned int digits = 0;
    *value = 0;
    while (**text >= '0' && **text <= '9') {
        if (++digits > DIGITS_LIMIT) return 0;
        *value = *value * 10u + (unsigned int)(*(*text)++ - '0');
    }
    return digits != 0;
}

/* The tabs (a page whose parent is a tab table), stock's MY MENU page and the engine's nodes are
 * not named by stock's names. */
static int named_node(FM_MenuId id, const struct menu_table **table, int *raw)
{
    unsigned int tab;
    if (id == FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU) || FM_StockMenu_xp4ModKey(id)) return 0;
    *table = FM_StockMenu_xp4Node(id, raw);
    return *table && !(*raw < 0 && FM_StockMenu_xp4TabPlace(id, &tab) >= 0);
}

/* The identity of the declaration behind node `id` of the engine's, or 0. */
static const char *mod_identity(FM_MenuId id)
{
    const unsigned int key = FM_StockMenu_xp4ModKey(id);
    return key && xpp_menu_row_identity ? xpp_menu_row_identity(key) : 0;
}

static const char *mod_reference(const char *identity)
{
    /* The name is copied or compared before the next call. */
    static char name[MOD_NAME_BYTES];
    unsigned int at = 0, index = 0;
    while (index < MOD_PREFIX_LENGTH) name[at++] = MOD_PREFIX[index++];
    for (index = 0; identity[index]; ++index) {
        if (at + 1u == sizeof name) return 0;
        name[at++] = identity[index];
    }
    name[at] = 0;
    return name;
}

const char *FM_MenuBody_stockReference(FM_MenuId id)
{
    /* The name is copied or compared before the next call. */
    static char name[PREFIX_LENGTH + 2u * DIGITS_LIMIT + 2u];
    const struct menu_table *table;
    const char *identity;
    char *at = name;
    int raw;
    unsigned int index;
    if (FM_StockMenu_xp4ModKey(id)) return (identity = mod_identity(id)) ? mod_reference(identity) : 0;
    if (!named_node(id, &table, &raw)) return 0;
    for (index = 0; index < PREFIX_LENGTH; ++index) *at++ = PREFIX[index];
    at = put_number(at, table->id);
    if (raw >= 0) {
        *at++ = 'k';
        at = put_number(at, table->rows[raw].key);
    }
    *at = 0;
    return name;
}

FM_MenuId FM_MenuBody_stockNamed(const char *name)
{
    const struct menu_table *table_named;
    const char *at = name;
    unsigned int index, table, key = 0;
    int row = 0, raw;
    FM_MenuId id;
    if (!name) return FM_MENU_NONE;
    for (index = 0; index < MOD_PREFIX_LENGTH && name[index] == MOD_PREFIX[index]; ++index) {}
    if (index == MOD_PREFIX_LENGTH) return FM_StockMenu_xp4ModNode(name + MOD_PREFIX_LENGTH);
    for (index = 0; index < PREFIX_LENGTH; ++index)
        if (*at++ != PREFIX[index]) return FM_MENU_NONE;
    if (!take_number(&at, &table)) return FM_MENU_NONE;
    if (*at == 'k') {
        ++at;
        if (!take_number(&at, &key)) return FM_MENU_NONE;
        row = 1;
    }
    if (*at) return FM_MENU_NONE;
    id = FM_StockMenu_xp4NodeOf(table, key, row);
    return named_node(id, &table_named, &raw) ? id : FM_MENU_NONE;
}

bool FM_MenuBody_stockPinnable(FM_MenuId id)
{
    const struct menu_table *table;
    int raw;
    return FM_StockMenu_xp4ModKey(id) ? mod_identity(id) != 0 : named_node(id, &table, &raw);
}
