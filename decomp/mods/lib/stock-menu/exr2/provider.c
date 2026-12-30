/* The EXR II stock menu catalog: stock's own pages and rows, read in place
 * and never written.
 *
 * Stock holds each menu as a node whose children table pairs a row key with
 * the node the row opens, and whose records table carries the row's resource
 * words. The root table holds the shooting, set-up, playback and Q roots.
 * A page id numbers a table the first time it is named, for this boot; a row
 * id is its page and its place in that page's table. Nothing keeps a copy of
 * the catalog: every read walks the live tables.
 *
 * The node layout, root roles and UI modes come from the body's checked
 * menu facts; the cursor layout stays with the menu-tree adapter. */
#include "fm_stock_menu_exr2.h"
#include "fm_stock_place_nodes.h"

#define ROW_BITS 12u
#define ROW_MASK ((1u << ROW_BITS) - 1u)
#define ROW_DISABLED 2u
#define ROW_HIDDEN 3u

enum {
    ROOT_SHOOTING = FM_STOCK_MENU_ROOT_SHOOTING,
    ROOT_SETUP = FM_STOCK_MENU_ROOT_SETUP,
    ROOT_PLAYBACK = FM_STOCK_MENU_ROOT_PLAYBACK,
    ROOT_COUNT
};

/* Page numbers name the table's place here: a page takes the next number the
 * first time it is named, and an id names it back for the rest of the boot. */
static const struct FM_StockMenuExr2Node *pages[FM_STOCK_MENU_PAGE_LIMIT];
static unsigned int pageCount;

/* Both arrays address words: a node whose table was never written is not a
 * table. */
static int readable(const struct FM_StockMenuExr2Node *node)
{
    return node && node->children && node->records &&
        !((uintptr_t)node->children & 3u) && !((uintptr_t)node->records & 3u);
}

static int tableEnd(const struct FM_StockMenuExr2Node *node, unsigned int raw)
{
    return node->children[raw].key == (int)FM_STOCK_MENU_EXR2_END_KEY &&
        !node->children[raw].node;
}

/* The rows the table states, ending at its sentinel; -1 when unreadable. */
static int rowTotal(const struct FM_StockMenuExr2Node *node)
{
    unsigned int raw;
    if (!readable(node)) return -1;
    for (raw = 0; raw < FM_STOCK_MENU_ROW_LIMIT; ++raw)
        if (tableEnd(node, raw)) return (int)raw;
    return -1;
}

static FM_StockMenuPage pageId(const struct FM_StockMenuExr2Node *node)
{
    unsigned int index;
    if (!node) return 0;
    for (index = 0; index < pageCount; ++index)
        if (pages[index] == node) return index + 1;
    if (pageCount == FM_STOCK_MENU_PAGE_LIMIT) return 0;
    pages[pageCount++] = node;
    return pageCount;
}

static const struct FM_StockMenuExr2Node *pageNode(FM_StockMenuPage page)
{
    return page && page <= pageCount ? pages[page - 1] : 0;
}

static FM_StockMenuRow rowId(FM_StockMenuPage page, unsigned int raw)
{
    return page << ROW_BITS | (raw + 1u);
}

static const struct FM_StockMenuExr2Node *rootNode(enum FM_StockMenuRoot root)
{
    const struct FM_StockMenuExr2Node *const *roots = FM_STOCK_MENU_EXR2_ROOTS();
    unsigned int index;
    if (!roots) return 0;
    switch (root) {
    case FM_STOCK_MENU_SHOOTING: index = ROOT_SHOOTING; break;
    case FM_STOCK_MENU_SETUP: index = ROOT_SETUP; break;
    case FM_STOCK_MENU_PLAYBACK: index = ROOT_PLAYBACK; break;
    default: return 0;
    }
    return roots[index];
}

static int isTopPage(const struct FM_StockMenuExr2Node *node)
{
    int index;
    for (index = 0; index < ROOT_COUNT; ++index)
        if (node && node == rootNode((enum FM_StockMenuRoot)index)) return 1;
    return 0;
}

/* Four and six are playback modes; stock shows PLAYBACK's menu there and
 * hides SHOOTING's. SET-UP applies in every mode. */
static int playing(void)
{
    unsigned int mode = FM_STOCK_MENU_EXR2_MODE();
    return mode == FM_STOCK_MENU_MODE_PLAY || mode == FM_STOCK_MENU_MODE_SETUP_PLAY;
}

static int topPageListed(const struct FM_StockMenuExr2Node *node)
{
    if (node && node == rootNode(FM_STOCK_MENU_PLAYBACK)) return playing();
    if (node && node == rootNode(FM_STOCK_MENU_SHOOTING)) return !playing();
    return 1;
}

/* Stock's own listing of row `raw`: its availability answer for the row's
 * key, read against the page's setting. -1 unreadable. */
static int rowStatus(const struct FM_StockMenuExr2Node *parent, unsigned int raw)
{
    int status = FM_STOCK_MENU_EXR2_AVAILABILITY((unsigned int)FM_StockMenuExr2_setting(parent),
                                         (unsigned int)parent->children[raw].key);
    return status >= 0 && status <= (int)ROW_HIDDEN ? status : -1;
}

/* A page holds settings as rows, not a value's options: its kind is a page
 * kind that opens rows of its own. A leaf-only type-5 table is a numeric
 * choice list, and a type-5 table of child settings alone is a stock field
 * editor (DATE/TIME, INTERVAL TIMER SHOOTING). */
static int pageTable(const struct FM_StockMenuExr2Node *child)
{
    unsigned int raw, total;
    int hasNode = 0, hasOption = 0;
    int type;
    if (!readable(child)) return 0;
    type = FM_StockMenuExr2_type(child);
    if (type != 0 && type != 5) return 0;
    total = (unsigned int)rowTotal(child);
    if (!total) return 0;
    for (raw = 0; raw < total; ++raw) {
        if (child->children[raw].node) hasNode = 1;
        else hasOption = 1;
    }
    if (type == 5 && !hasOption) return 0;
    return hasNode && !hasOption;
}

static int fillRow(FM_StockMenuPage page, unsigned int raw, struct FM_StockMenuItem *item)
{
    const struct FM_StockMenuExr2Node *node = pageNode(page), *child;
    int total, status, setting;
    if (!item) return -1;
    if (!node) return 0;
    total = rowTotal(node);
    if (total < 0) return -1;
    if (raw >= (unsigned int)total) return 0;
    child = node->children[raw].node;
    status = rowStatus(node, raw);
    if (status < 0) return -1;
    item->id = rowId(page, raw);
    /* Stock labels a root's rows with record word 0 and a child's rows with
     * word 1 (selection_tree_renderer's draw reads each). The caption
     * resource carries the row's own icon; no separate artwork word exists
     * on this generation. */
    item->caption = (FM_StockResource)node->records[raw].word[isTopPage(node) ? 0 : 1];
    item->artwork = 0;
    item->child = 0;
    item->setting = 0;
    setting = child ? FM_StockMenuExr2_setting(child) : 0;
    if (pageTable(child)) {
        item->kind = FM_STOCK_MENU_PAGE;
        item->child = pageId(child);
        if (!item->child) return -1;
    } else if (setting) {
        item->kind = FM_STOCK_MENU_SETTING;
        item->setting = (FM_StockSetting)setting;
    } else if (!child) {
        /* Stock's own key handler runs a row with a key and record but no
         * child node. */
        item->kind = FM_STOCK_MENU_COMMAND;
    } else {
        item->kind = FM_STOCK_MENU_INFO;
    }
    item->listed = status != (int)ROW_HIDDEN && topPageListed(node);
    item->key = (unsigned int)node->children[raw].key;
    item->status = (unsigned int)status;
    return 1;
}

int FM_StockMenu_capabilities(struct FM_StockMenuCapabilities *out)
{
    const struct FM_StockMenuExr2Node *const *roots = FM_STOCK_MENU_EXR2_ROOTS();
    if (!out) return -1;
    out->q_layout = roots && readable(roots[FM_STOCK_MENU_ROOT_QUICK_MENU]);
    out->fn_layout = readable(&stock_fn_buttons);
    return 1;
}

int FM_StockMenu_root(enum FM_StockMenuRoot root, FM_StockMenuPage *page)
{
    const struct FM_StockMenuExr2Node *node;
    FM_StockMenuPage id;
    if (!page) return -1;
    node = rootNode(root);
    if (!node) return 0;
    if (rowTotal(node) < 0) return -1;
    id = pageId(node);
    if (!id) return -1;
    *page = id;
    return 1;
}

int FM_StockMenu_place(FM_StockMenuPlace place, FM_StockMenuRow *row)
{
    const struct FM_StockMenuExr2Node *node, *page;
    unsigned int key, raw, total;
    int count;
    FM_StockMenuPage pageNumber;
    if (!row) return -1;
    if (place == FM_STOCK_MENU_PLACE_NONE || place >= FM_STOCK_MENU_PLACE_COUNT) return 0;
    node = FM_StockMenu_anchor(place);
    if (node) {
        page = FM_StockMenuExr2_parent(node);
        if (!page) return 0;    /* a top-level page has no opening row */
        count = rowTotal(page);
        if (count < 0) return -1;
        total = (unsigned int)count;
        for (raw = 0; raw < total; ++raw) {
            if (page->children[raw].node != node) continue;
            pageNumber = pageId(page);
            if (!pageNumber) return -1;
            *row = rowId(pageNumber, raw);
            return 1;
        }
        return 0;
    }
    if (!FM_StockMenu_anchorKey(place, &page, &key)) return 0;
    if (!readable(page)) return 0;    /* a body without this table has no place */
    count = rowTotal(page);
    if (count < 0) return -1;
    total = (unsigned int)count;
    for (raw = 0; raw < total; ++raw) {
        if ((unsigned int)page->children[raw].key != key) continue;
        pageNumber = pageId(page);
        if (!pageNumber) return -1;
        *row = rowId(pageNumber, raw);
        return 1;
    }
    return 0;
}

int FM_StockMenu_rowCount(FM_StockMenuPage page, unsigned int *count)
{
    const struct FM_StockMenuExr2Node *node = pageNode(page);
    int total;
    if (!count) return -1;
    if (!node) return 0;
    total = rowTotal(node);
    if (total < 0) return -1;
    *count = (unsigned int)total;
    return 1;
}

int FM_StockMenu_row(FM_StockMenuPage page, unsigned int index,
                     struct FM_StockMenuItem *item)
{
    return fillRow(page, index, item);
}

int FM_StockMenu_find(FM_StockMenuRow row, struct FM_StockMenuItem *item)
{
    FM_StockMenuPage page;
    unsigned int raw;
    if (!item) return -1;
    if (!row) return 0;
    page = row >> ROW_BITS;
    raw = row & ROW_MASK;
    if (!raw || !pageNode(page)) return 0;
    return fillRow(page, raw - 1u, item);
}

int FM_StockMenu_rowPage(FM_StockMenuRow row, FM_StockMenuPage *page, unsigned int *index)
{
    FM_StockMenuPage number;
    unsigned int raw;
    if (!page || !index) return -1;
    if (!row) return 0;
    number = row >> ROW_BITS;
    raw = row & ROW_MASK;
    if (!raw || !pageNode(number)) return 0;
    *page = number;
    *index = raw - 1u;
    return 1;
}

int FM_StockMenu_parent(FM_StockMenuPage page, FM_StockMenuPage *parent, unsigned int *index)
{
    const struct FM_StockMenuExr2Node *node = pageNode(page), *up;
    int total;
    unsigned int raw;
    FM_StockMenuPage number;
    if (!parent || !index) return -1;
    if (!node) return 0;
    up = FM_StockMenuExr2_parent(node);
    if (!up) return 0;
    total = rowTotal(up);
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw) {
        if (up->children[raw].node != node) continue;
        number = pageId(up);
        if (!number) return -1;
        *parent = number;
        *index = raw;
        return 1;
    }
    return 0;
}

int FM_StockMenu_rowByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *row)
{
    const struct FM_StockMenuExr2Node *node = pageNode(page);
    int total;
    unsigned int raw;
    if (!row) return -1;
    if (!node) return 0;
    total = rowTotal(node);
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw) {
        if ((unsigned int)node->children[raw].key != key) continue;
        *row = rowId(page, raw);
        return 1;
    }
    return 0;
}

int FM_StockMenu_pageSetting(FM_StockMenuPage page, FM_StockSetting *setting)
{
    const struct FM_StockMenuExr2Node *node = pageNode(page);
    int value;
    if (!setting) return -1;
    if (!node) return 0;
    value = FM_StockMenuExr2_setting(node);
    if (!value) return 0;
    *setting = (FM_StockSetting)value;
    return 1;
}

static const struct FM_StockMenuExr2Node *quickRoot(void)
{
    const struct FM_StockMenuExr2Node *const *roots = FM_STOCK_MENU_EXR2_ROOTS();
    return roots ? roots[FM_STOCK_MENU_ROOT_QUICK_MENU] : 0;
}

unsigned int FM_StockMenu_qCount(void)
{
    int total = rowTotal(quickRoot());
    return total > 0 ? (unsigned int)total : 0;
}

int FM_StockMenu_qSetting(unsigned int slot, FM_StockSetting *setting)
{
    const struct FM_StockMenuExr2Node *quick = quickRoot(), *child;
    int total, value;
    if (!setting) return -1;
    if (!quick) return 0;
    total = rowTotal(quick);
    if (total < 0) return -1;
    if (slot >= (unsigned int)total) return 0;
    child = quick->children[slot].node;
    value = child ? FM_StockMenuExr2_setting(child) : 0;
    if (!value) return 0;
    *setting = (FM_StockSetting)value;
    return 1;
}

static int quickChild(unsigned int slot, const struct FM_StockMenuExr2Node **child)
{
    const struct FM_StockMenuExr2Node *quick = quickRoot();
    int total;
    if (!child) return -1;
    if (!quick) return 0;
    total = rowTotal(quick);
    if (total < 0) return -1;
    if (slot >= (unsigned int)total) return 0;
    *child = quick->children[slot].node;
    return *child ? 1 : 0;
}

int FM_StockMenu_qKey(unsigned int slot, unsigned int *key)
{
    const struct FM_StockMenuExr2Node *child;
    int found;
    if (!key) return -1;
    found = quickChild(slot, &child);
    if (found <= 0) return found;
    *key = (unsigned int)ui_translate_setting_value(1, 0xad, FM_StockMenuExr2_setting(child));
    return 1;
}

int FM_StockMenu_qVisitChoices(unsigned int slot, FM_StockMenuQVisitor visit, void *context)
{
    const struct FM_StockMenuExr2Node *child;
    int found, total;
    if (!visit) return -1;
    found = quickChild(slot, &child);
    if (found <= 0) return found;
    total = rowTotal(child);
    if (total < 0) return -1;
    for (unsigned int raw = 0; raw < (unsigned int)total; ++raw) {
        unsigned int key = (unsigned int)child->children[raw].key;
        int status = FM_STOCK_MENU_EXR2_AVAILABILITY(
            (unsigned int)FM_StockMenuExr2_setting(child), key);
        if (FM_StockMenuExr2_type(child) != 5 && status == (int)ROW_HIDDEN) continue;
        if (!visit(context, key, status < (int)ROW_DISABLED)) break;
    }
    return 1;
}

int FM_StockMenu_qChoiceCount(unsigned int slot, unsigned int *count)
{
    const struct FM_StockMenuExr2Node *child;
    unsigned int raw, shown = 0;
    int found, total;
    if (!count) return -1;
    found = quickChild(slot, &child);
    if (found <= 0) return found;
    total = rowTotal(child);
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw)
        if (FM_StockMenuExr2_type(child) == 5 ||
            FM_STOCK_MENU_EXR2_AVAILABILITY((unsigned int)FM_StockMenuExr2_setting(child),
                (unsigned int)child->children[raw].key) != (int)ROW_HIDDEN)
            ++shown;
    *count = shown;
    return 1;
}

int FM_StockMenu_qChoiceKey(unsigned int slot, unsigned int index, unsigned int *key)
{
    const struct FM_StockMenuExr2Node *child;
    unsigned int raw;
    int found, total;
    if (!key) return -1;
    found = quickChild(slot, &child);
    if (found <= 0) return found;
    total = rowTotal(child);
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw) {
        if (FM_StockMenuExr2_type(child) != 5 &&
            FM_STOCK_MENU_EXR2_AVAILABILITY((unsigned int)FM_StockMenuExr2_setting(child),
                (unsigned int)child->children[raw].key) == (int)ROW_HIDDEN)
            continue;
        if (index-- == 0) {
            *key = (unsigned int)child->children[raw].key;
            return 1;
        }
    }
    return 0;
}

int FM_StockMenu_qChoiceAllowed(unsigned int slot, unsigned int key, unsigned int *allowed)
{
    const struct FM_StockMenuExr2Node *child;
    int found, total, status;
    unsigned int raw;
    if (!allowed) return -1;
    found = quickChild(slot, &child);
    if (found <= 0) return found;
    total = rowTotal(child);
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw)
        if ((unsigned int)child->children[raw].key == key) break;
    if (raw == (unsigned int)total) return 0;
    status = FM_STOCK_MENU_EXR2_AVAILABILITY((unsigned int)FM_StockMenuExr2_setting(child), key);
    *allowed = status < (int)ROW_DISABLED;
    return 1;
}

int FM_StockMenu_qRecord(FM_StockSetting setting, unsigned int key, unsigned int word,
                         FM_StockResource *resource)
{
    const struct FM_StockMenuExr2Node *quick = quickRoot(), *child;
    unsigned int slot, raw;
    int total, childTotal;
    if (!resource) return -1;
    if (word >= FM_STOCK_MENU_EXR2_RECORD_WORDS) return -1;
    if (!quick) return 0;
    total = rowTotal(quick);
    if (total < 0) return -1;
    for (slot = 0; slot < (unsigned int)total; ++slot) {
        child = quick->children[slot].node;
        if (!child || (unsigned int)FM_StockMenuExr2_setting(child) != setting) continue;
        childTotal = rowTotal(child);
        if (childTotal < 0) return -1;
        for (raw = 0; raw < (unsigned int)childTotal; ++raw)
            if ((unsigned int)child->children[raw].key == key) {
                *resource = (FM_StockResource)(unsigned int)child->records[raw].word[word];
                return 1;
            }
        return 0;
    }
    return 0;
}

int FM_StockMenu_qTileRecord(unsigned int slot, unsigned int word, FM_StockResource *resource)
{
    const struct FM_StockMenuExr2Node *quick = quickRoot();
    int total;
    if (!resource) return -1;
    if (word >= FM_STOCK_MENU_EXR2_RECORD_WORDS) return -1;
    if (!quick) return 0;
    total = rowTotal(quick);
    if (total < 0) return -1;
    if (slot >= (unsigned int)total) return 0;
    *resource = (FM_StockResource)(unsigned int)quick->records[slot].word[word];
    return 1;
}

unsigned int FM_StockMenu_fnCount(void)
{
    int total = rowTotal(&stock_fn_buttons);
    return total > 0 ? (unsigned int)total : 0;
}

int FM_StockMenu_fnSetting(unsigned int button, FM_StockSetting *setting)
{
    const struct FM_StockMenuExr2Node *page = &stock_fn_buttons;
    const struct FM_StockMenuExr2Node *child;
    int total, value;
    if (!setting) return -1;
    total = rowTotal(page);
    if (total < 0) return 0;
    if (button >= (unsigned int)total) return 0;
    child = page->children[button].node;
    value = child ? FM_StockMenuExr2_setting(child) : 0;
    if (!value) return 0;
    *setting = (FM_StockSetting)value;
    return 1;
}
