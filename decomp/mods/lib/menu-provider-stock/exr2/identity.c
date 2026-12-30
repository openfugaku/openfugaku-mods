/* The EXR II stock rows as portable names: the target's stock occurrences
 * (occurrences.json) read through the pages its stock menu provider names,
 * in both directions, and nothing else. A name the body does not bind stays
 * unresolved, as does a bound name whose row the current table lacks. */
#include "fm_stock_identity.h"
#include "../include/fm_stock_menu_native.h"
#include "fm_menu_body.h"
#include "x70_menu_types.h"
#include <string.h>

#define ROW_LIMIT 1000u

struct entry {
    const char *reference;
    FM_StockMenuPlace page;
    unsigned int key;
};

#if FM_STOCK_IDENTITY_COUNT
static const struct entry entries[] = {
#define ENTRY(reference, page_anchor, stock_key) {reference, page_anchor, stock_key},
    FM_STOCK_IDENTITY_ROWS(ENTRY)
#undef ENTRY
};
#else
static const struct entry entries[1];
#endif
#define ENTRIES ((unsigned int)FM_STOCK_IDENTITY_COUNT)

/* The place of key `key` in `page`'s child table, shown or hidden, or -1. */
static int row_at(const struct x70_menu_node *page, unsigned int key)
{
    unsigned int raw;
    if (!page || !page->children_18) return -1;
    for (raw = 0; raw < ROW_LIMIT; ++raw) {
        if ((unsigned int)page->children_18[raw].key == key) return (int)raw;
        if (page->children_18[raw].key == X70_MENU_CHILD_END_KEY) break;
    }
    return -1;
}

const char *FM_MenuBody_stockReference(FM_MenuId id)
{
    const struct x70_menu_node *page;
    unsigned int raw, key, place;
    if (!FM_StockMenu_nativeRow(id, &page, &raw) || !page || !page->children_18) return 0;
    key = (unsigned int)page->children_18[raw].key;
    for (place = 0; place < ENTRIES; ++place)
        if (entries[place].key == key && FM_StockMenu_anchor(entries[place].page) == page)
            return entries[place].reference;
    return 0;
}

FM_MenuId FM_MenuBody_stockNamed(const char *reference)
{
    const struct x70_menu_node *page;
    unsigned int place;
    int raw;
    if (!reference) return FM_MENU_NONE;
    for (place = 0; place < ENTRIES; ++place) {
        if (strcmp(entries[place].reference, reference)) continue;
        page = FM_StockMenu_anchor(entries[place].page);
        raw = row_at(page, entries[place].key);
        return raw < 0 ? FM_MENU_NONE : FM_StockMenu_rowId(page, (unsigned int)raw);
    }
    return FM_MENU_NONE;
}

bool FM_MenuBody_stockPinnable(FM_MenuId id)
{
    return FM_MenuBody_stockReference(id) != 0;
}
