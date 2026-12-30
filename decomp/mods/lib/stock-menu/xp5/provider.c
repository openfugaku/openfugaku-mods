/* The X-Processor 5 stock menu catalog: stock's menu nodes read in place
 * and never written (../include/fm_stock_menu.h).
 *
 * Stock keeps its menus as nodes (struct fm_menu_node, lib/menu/xp5-tree).
 * A node lists rows, {key, child node} pairs ending at the row-end key, with
 * one record of twelve 8-byte fields per row. STOCK_MENU_REGISTRY_LOOKUP(n)
 * answers the node stock's registry holds under number n; the still menu,
 * the movie menu and the playback menu are the registry's
 * STOCK_MENU_ROOT_STILL, _MOVIE and _PLAYBACK. A menu's rows are its tabs;
 * SET UP is a tab of each and no menu of its own.
 *
 * A page is a node, numbered when it is first named; a row id is its page's
 * number and its place in the node.
 *
 * What a row is follows from the node it opens, by what that node's records
 * hold, which is also what stock's own list draws from:
 *
 * - no node, or a node without rows: a command;
 * - a node with a row that has the value field (FIELD_VALUE): a setting,
 *   and the node its page of choices. The field is what stock's menu writes
 *   beside the row for the choice in use, a text or a picture;
 * - a node whose every row has a label (FIELD_LABEL or FIELD_HELP) and none
 *   a value: a page;
 * - any other node: a screen stock draws itself, a setting without a page.
 *
 * A tab's rows keep their label in FIELD_VALUE, and a tab is named by
 * FIELD_TITLE of its first row. Every other row is named by the first text
 * among FIELD_LABEL, FIELD_VALUE and FIELD_HELP of its own record: a page's
 * rows keep it in the first, a page of two settings (GRAIN EFFECT) in the
 * last.
 *
 * A row's status is stock's STOCK_MENU_AVAILABILITY(node's setting, row's
 * key), the call stock's own row reader makes: 2 dims a row and 3 leaves it
 * out. For a setting's choices it is asked through that reader,
 * STOCK_SETTING_ROW(menu, setting, row, descriptor), which finds the node of
 * the setting in a menu down to the pages of its tabs and writes the row's
 * key and status: a mod that hooks the reader's calls of the test (HIDE
 * FILMS hides films so) is then answered here as in stock's own lists. A
 * choice the reader does not reach (a list inside a list, such as ACROS's
 * filters) is asked directly. A menu's own rows are the exception: stock answers 3 for tabs its
 * menu shows (SET UP, NETWORK/USB SETTING, PLAY BACK MENU), so a tab is
 * never left out here, and 2 still dims one (MY MENU while it is empty).
 * The choice in use is STOCK_SETTING_VALUE_GET(node's setting), the key
 * stock's menu shows. For ISO (SETTING_ISO) stock's menu maps that key
 * itself, as its routine that picks a list's selected key does: a key that
 * STOCK_MENU_ISO_AUTO(0, key) calls automatic stands for the ISO AUTO
 * profile of the camera's mode, whose key is
 * STOCK_MENU_ISO_AUTO_KEY(record mode word) (AUTO1 to AUTO3).
 *
 * For a few settings stock's menu does not write a choice's value field but
 * a text its UI library composes from the settings in use.
 * STOCK_MENU_TEXT_TONE_CURVE(setting) composes TONE CURVE's for the still
 * or the movie setting; STOCK_MENU_TEXT_MONOCHROMATIC_COLOR() and
 * _MOVIE() compose MONOCHROMATIC COLOR's. Each answers the address of
 * stock's buffer. The row is known by the setting of the node it opens.
 *
 * GRAIN EFFECT's row opens a page of two settings, and stock's page code
 * writes beside it a text or an artwork it picks from both
 * (FM_StockMenu_rowSummary): the facts SETTING_GRAIN_ROUGHNESS and
 * SETTING_GRAIN_SIZE, STOCK_MENU_GRAIN_OFF_KEY with the text
 * STOCK_MENU_GRAIN_OFF, and the first of four artworks,
 * STOCK_MENU_GRAIN_ARTWORK.
 *
 * Where stock names a row with pictures of its font that stand for words
 * (a film's logo, a volume level, an image size, a shutter type's letters)
 * or names a choice by its
 * artwork alone, the body's fact STOCK_MENU_WORDS gives the row words of
 * this project's own: pairs of a stock resource (the text number of the
 * row's name, or the artwork of a choice without one) and the number of
 * the words in `words` below. A text number stands for the same name in
 * every list that uses it, so one pair serves every film list.
 *
 * A slider's choices (LCD BRIGHTNESS, PLAYBACK VOLUME) have no text number
 * and no artwork: their label field holds the address of a short string of
 * stock's own ("+5", "10"), in the part of the image STOCK_MENU_STRINGS to
 * STOCK_MENU_STRINGS_END. Such a string is the choice's name in words.
 *
 * The camera's mode is stock's record mode, the word STOCK_RECORD_MODE:
 * STOCK_RECORD_MODE_MOVIE while the camera is set to record movies, when
 * stock reads its movie settings (the movie SELF-TIMER and not the still
 * one, and so on), any other value while it takes stills.
 *
 * Stock's tabs are told apart by their row's key in the menu's node, the
 * same in every menu that has the tab: STOCK_MENU_TABS pairs a key with an
 * enum FM_StockMenuTab. A node keeps the rows stock shows on one screen of
 * it (rows_per_page) and its title in FIELD_TITLE of its records.
 *
 * STOCK_MENU_PICTURE_WORDS pairs a picture of stock's font (its code point)
 * that stands for letters with the number of the catalog's words for it. */
#include <stdint.h>
#include "../include/fm_stock_menu.h"
#include "../include/fm_stock_menu_mode.h"
#include "../include/fm_stock_menu_pages.h"
#include "../include/fm_stock_menu_text.h"
#include "../include/fm_stock_menu_aim.h"
#define FM_STOCK_MENU_STATUS_DEFINED_HERE
#include "../include/fm_stock_menu_status.h"
#include "fm_menu_xp5.h"
#include "stock_menu_xp5_target.generated.h"

typedef struct fm_menu_node *(*lookup_fn)(int number);
typedef int (*availability_fn)(int setting, int key);
typedef int (*node_row_fn)(int menu, int setting, unsigned int row, uint32_t *descriptor);
typedef int (*value_get_fn)(int setting);
typedef int (*iso_auto_fn)(int way, int key);
typedef int (*iso_auto_key_fn)(unsigned int record_mode);
typedef const char *(*compose_fn)(int argument);

enum {
    PAGES = 1280,            /* the three menus hold about a thousand nodes with rows */
    ROW_LIMIT = 256,
    ROW_HIDDEN = 3,
    FIELD_TITLE = STOCK_MENU_XP5_STOCK_MENU_RECORD_TITLE,
    FIELD_VALUE = STOCK_MENU_XP5_STOCK_MENU_RECORD_VALUE,
    FIELD_LABEL = STOCK_MENU_XP5_STOCK_MENU_RECORD_LABEL,
    FIELD_HELP = STOCK_MENU_XP5_STOCK_MENU_RECORD_HELP,
    ARTWORK_MASK = 0xff000000u,
};

enum shape { COMMAND, PAGE, CHOICES, SCREEN };

/* Words of this project's own for names stock writes with pictures, by the
 * number STOCK_MENU_WORDS gives them. The wording is the camera menu's. */
static const char *const words[] = {
    [1] = "PROVIA/STANDARD",
    [2] = "Velvia/VIVID",
    [3] = "ASTIA/SOFT",
    [4] = "ETERNA/CINEMA",
    [5] = "ACROS",
    [6] = "ACROS+Ye FILTER",
    [7] = "ACROS+R FILTER",
    [8] = "ACROS+G FILTER",
    /* Volume levels, loudest last: stock draws one to three arcs. */
    [9] = "1",
    [10] = "2",
    [11] = "3",
    /* AE BKT's sequences and a command dial's direction, which stock draws
     * with arrows. */
    [12] = "0 > + > -",
    [13] = "0 > - > +",
    [14] = "- > 0 > +",
    [15] = "+ > 0 > -",
    [16] = "- <-> +",
    [17] = "+ <-> -",
    /* IMAGE SIZE: a size letter and an aspect ratio, both pictures. */
    [18] = "L 3:2",
    [19] = "L 16:9",
    [20] = "L 1:1",
    [21] = "L 4:3",
    [22] = "L 5:4",
    [23] = "M 3:2",
    [24] = "M 16:9",
    [25] = "M 1:1",
    [26] = "M 4:3",
    [27] = "M 5:4",
    [28] = "S 3:2",
    [29] = "S 16:9",
    [30] = "S 1:1",
    [31] = "S 4:3",
    [32] = "S 5:4",
    /* SOUND SET-UP's shutter rows: stock draws the shutter type's letters
     * (MS and EF, ES) as pictures before the name. */
    [33] = "MS EF ELECTRONIC SHUTTER VOLUME",
    [34] = "MS EF ELECTRONIC SHUTTER SOUND",
    [35] = "ES ELECTRONIC SHUTTER VOLUME",
    [36] = "ES ELECTRONIC SHUTTER SOUND",
    /* Rows stock lists twice on a page, once with its still camera's
     * picture and once with its movie camera's: the picture's meaning in
     * stock's own words (STILL MENU RESET, MOVIE MENU RESET). */
    [37] = "STILL MY MENU SETTING",
    [38] = "MOVIE MY MENU SETTING",
    [39] = "STILL Q MENU BACKGROUND",
    [40] = "MOVIE Q MENU BACKGROUND",
    [41] = "STILL EDIT/SAVE QUICK MENU",
    [42] = "MOVIE EDIT/SAVE QUICK MENU",
    [43] = "STILL FOCUS RING OPERATION",
    [44] = "MOVIE FOCUS RING OPERATION",
    /* Stock draws the electronic shutter's letters (ES) and instax's name
     * as pictures. */
    [45] = "PRE-SHOT ES",
    [46] = "instax IMAGE QUALITY MODE",
    /* The shutter types' letters, which stock draws as pictures in names
     * and help texts (STOCK_MENU_PICTURE_WORDS). */
    [47] = "MS",
    [48] = "EF",
    [49] = "ES",
    /* Rows whose picture holds a word: stock writes the language's own
     * word for LANGUAGE before /LANG., and a dial with S.S. before
     * OPERATION. */
    [50] = "LANGUAGE/LANG.",
    [51] = "S.S. OPERATION",
    /* Pictures that stand for letters: the DPOF mark after PRINT ORDER,
     * the instax logo before PRINTER PRINT and IMAGE QUALITY MODE. */
    [52] = "(DPOF)",
    [53] = "instax",
};
enum { WORDS = sizeof words / sizeof words[0] };

/* The registry number of each menu, or -1 for a menu this body has not. */
static const int menus[FM_STOCK_MENU_ROOTS] = {
    [FM_STOCK_MENU_SHOOTING] = STOCK_MENU_XP5_STOCK_MENU_ROOT_STILL,
    [FM_STOCK_MENU_SETUP] = -1,
    [FM_STOCK_MENU_PLAYBACK] = STOCK_MENU_XP5_STOCK_MENU_ROOT_PLAYBACK,
    [FM_STOCK_MENU_MOVIE] = STOCK_MENU_XP5_STOCK_MENU_ROOT_MOVIE,
};

/* The pages that have a number: a page takes the first free one when it is
 * first named. */
static const struct fm_menu_node *pages[PAGES];

static const struct fm_menu_node *menu(unsigned int root)
{
    if (menus[root] < 0) return 0;
    return ((lookup_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_REGISTRY_LOOKUP)(menus[root]);
}

/* The menu `node` is, as the registry answers it, or `node` itself. A mod
 * that adds rows to a menu (lib/menu/xp5-registry) has the registry answer its
 * own copy of the menu, in which only the pages down to its rows are
 * copies: every other tab still names stock's menu as its parent. A copy
 * keeps every field of stock's node but its rows. */
static const struct fm_menu_node *registered(const struct fm_menu_node *node)
{
    unsigned int root;
    for (root = 0; node && !node->parent && root < FM_STOCK_MENU_ROOTS; ++root) {
        const struct fm_menu_node *found = menu(root);
        if (found && found != node && !found->parent && found->index == node->index &&
            found->kind == node->kind && found->setting == node->setting && found->records == node->records)
            return found;
    }
    return node;
}

static int is_menu(const struct fm_menu_node *node)
{
    unsigned int root;
    node = registered(node);
    for (root = 0; node && root < FM_STOCK_MENU_ROOTS; ++root)
        if (menu(root) == node) return 1;
    return 0;
}

static unsigned int rows(const struct fm_menu_node *node)
{
    unsigned int count = 0;
    if (!node || !node->children) return 0;
    while (node->children[count].key != FM_MENU_END_KEY)
        if (++count == ROW_LIMIT) return 0;
    return count;
}

static uint64_t field(const struct fm_menu_node *node, unsigned int raw, unsigned int which)
{
    const unsigned char *record;
    uint64_t value = 0;
    unsigned int at;
    if (!node->records) return 0;
    record = node->records + raw * FM_MENU_RECORD_BYTES + which * 8u;
    for (at = 0; at < 8; ++at) value |= (uint64_t)record[at] << (8 * at);
    return value;
}

static FM_StockResource text(uint64_t resource)
{
    return resource && resource <= STOCK_MENU_XP5_UILIB_TEXT_LAST ? (FM_StockResource)resource : 0;
}

static FM_StockResource artwork(uint64_t resource)
{
    return resource >> 32 == 0 && (resource & ARTWORK_MASK) == ARTWORK_MASK ? (FM_StockResource)resource : 0;
}

/* What node `node` holds: a setting's choices, a page's rows, or neither. */
static enum shape shape(const struct fm_menu_node *node)
{
    unsigned int raw, count = rows(node);
    int labeled = 1;
    if (!count) return COMMAND;
    if (is_menu(node->parent)) return PAGE;
    for (raw = 0; raw < count; ++raw) {
        if (field(node, raw, FIELD_VALUE)) return CHOICES;
        if (!text(field(node, raw, FIELD_LABEL)) && !text(field(node, raw, FIELD_HELP))) labeled = 0;
    }
    return labeled ? PAGE : SCREEN;
}

/* Stock's status of row `raw` of `node`: read by stock's row reader where
 * the node is a setting's choices in a menu the reader searches and the
 * reader answers the row's key, else by the test itself. */
static int status_read(const struct fm_menu_node *node, unsigned int raw)
{
    const int key = node->children[raw].key;
    if (shape(node) == CHOICES) {
        const struct fm_menu_node *top = node;
        unsigned int root;
        while (top->parent) top = top->parent;
        top = registered(top);
        for (root = 0; root < FM_STOCK_MENU_ROOTS; ++root) {
            uint32_t descriptor[4] = {0, 0, 0, 0};
            if (menus[root] < 0 || menu(root) != top) continue;
            if (((node_row_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_SETTING_ROW)(menus[root], node->setting, raw,
                                                                           descriptor) == 1 &&
                (int)descriptor[0] == key && descriptor[1] <= ROW_HIDDEN)
                return (int)descriptor[1];
            break;
        }
    }
    return ((availability_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_AVAILABILITY)(node->setting, key);
}

/* ---- Statuses kept between two moments (fm_stock_menu_status.h) ---------- */

/* One kept status is one word, written and read whole, so a read on
 * another task sees a status or none: where the node is, as its distance
 * from this table (nothing is kept for a node 2 GiB or more away), in the
 * low half, above it the row, the status and the period it was read in. */
/* A tab with its rail and the pages around it is some 200 statuses; four
 * places are tried for each, so that two rows seldom take each other's. */
enum { STATUS_KEPT = 512, STATUS_WAYS = 4, STATUS_PERIODS = 1u << 16 };
static uint64_t status_kept[STATUS_KEPT];
static volatile uint32_t status_period; /* 0: nothing is kept */
struct FM_StockMenuStatusCounts FM_StockMenu_statusCounts;

void FM_StockMenu_statusNext(void)
{
    uint32_t period = status_period;
    unsigned int at;
    if (!period) return;
    if (++period == STATUS_PERIODS) {
        /* The numbers begin again: nothing of an earlier period may stay. */
        for (at = 0; at < STATUS_KEPT; ++at) status_kept[at] = 0;
        period = 1;
    }
    status_period = period;
    ++FM_StockMenu_statusCounts.periods;
}

void FM_StockMenu_statusKeep(void)
{
    if (!status_period) status_period = 1;
    FM_StockMenu_statusNext();
}

static int status_of(const struct fm_menu_node *node, unsigned int raw)
{
    const intptr_t away = (intptr_t)((uintptr_t)node - (uintptr_t)status_kept);
    const uint32_t place = (uint32_t)(uintptr_t)away;
    const uint32_t period = status_period;
    uint64_t key;
    unsigned int slot, way, put = STATUS_KEPT;
    static unsigned int turn;
    int status;
    if (!period || away != (int32_t)place || raw >= ROW_LIMIT) return status_read(node, raw);
    /* Bits 0..31 the node, 32..39 the row, 40..43 the status, 44..59 the
     * period; a period is never 0, so an empty word matches nothing. */
    key = (uint64_t)place | (uint64_t)raw << 32 | (uint64_t)period << 44;
    slot = ((place >> 3) * 2654435761u + raw * 40503u) >> 12;
    for (way = 0; way < STATUS_WAYS; ++way) {
        const unsigned int at = (slot + way) % STATUS_KEPT;
        const uint64_t word = status_kept[at];
        if ((word & ~((uint64_t)15u << 40)) == key) {
            ++FM_StockMenu_statusCounts.kept;
            return (int)(word >> 40 & 15u);
        }
        /* A place whose answer is of an earlier period is free. */
        if (put == STATUS_KEPT && (uint32_t)(word >> 44) != period) put = at;
    }
    if (put == STATUS_KEPT) put = (slot + turn++ % STATUS_WAYS) % STATUS_KEPT;
    status = status_read(node, raw);
    ++FM_StockMenu_statusCounts.asked;
    /* The period the answer belongs to is the one it was asked in: an
     * answer that a next period overtook is not kept. */
    if (status >= 0 && status < 16 && status_period == period)
        status_kept[put] = key | (uint64_t)(unsigned int)status << 40;
    return status;
}

/* The number of page `node`, given now when it has none; 0 when the table
 * is full. */
static FM_StockMenuPage number(const struct fm_menu_node *node)
{
    unsigned int at;
    for (at = 0; at < PAGES && pages[at]; ++at)
        if (pages[at] == node) return at + 1;
    if (at == PAGES) return 0;
    pages[at] = node;
    return at + 1;
}

static const struct fm_menu_node *page_node(FM_StockMenuPage page)
{
    return page && page <= PAGES ? pages[page - 1] : 0;
}

/* The node and place a row id names, or null. */
static const struct fm_menu_node *row_node(FM_StockMenuRow row, unsigned int *raw)
{
    const struct fm_menu_node *node = page_node(row >> 16);
    *raw = (row & 0xffffu) - 1;
    return node && *raw < rows(node) ? node : 0;
}

static FM_StockResource caption(const struct fm_menu_node *node, unsigned int raw)
{
    static const unsigned char tab[] = {FIELD_VALUE, FIELD_LABEL, FIELD_HELP};
    static const unsigned char other[] = {FIELD_LABEL, FIELD_VALUE, FIELD_HELP};
    const unsigned char *order = is_menu(node->parent) ? tab : other;
    const struct fm_menu_node *child = node->children[raw].child;
    unsigned int at;
    for (at = 0; at < sizeof tab; ++at) {
        FM_StockResource found = text(field(node, raw, order[at]));
        if (found) return found;
    }
    /* A tab is named by the records of its own rows. */
    return is_menu(node) && rows(child) ? text(field(child, 0, FIELD_TITLE)) : 0;
}

static int describe(const struct fm_menu_node *node, unsigned int raw, struct FM_StockMenuItem *item)
{
    const struct fm_menu_node *child = node->children[raw].child;
    enum shape opens = shape(child);
    FM_StockMenuPage page = number(node), child_page = 0;
    if (!page) return -1;
    if (opens == PAGE || opens == CHOICES) {
        child_page = number(child);
        if (!child_page) return -1;
    }
    *item = (struct FM_StockMenuItem){
        .id = page << 16 | (raw + 1),
        .kind = opens == COMMAND ? FM_STOCK_MENU_COMMAND : opens == PAGE ? FM_STOCK_MENU_PAGE : FM_STOCK_MENU_SETTING,
        .caption = caption(node, raw),
        .artwork = artwork(field(node, raw, FIELD_VALUE)),
        .child = child_page,
        .setting = opens == CHOICES || opens == SCREEN ? (FM_StockSetting)child->setting : 0,
        .key = (unsigned int)node->children[raw].key,
        .status = (unsigned int)status_of(node, raw),
    };
    if (is_menu(node) && item->status == ROW_HIDDEN) item->status = 0;
    item->listed = item->status != ROW_HIDDEN;
    return 1;
}

int FM_StockMenu_capabilities(struct FM_StockMenuCapabilities *out)
{
    if (!out) return -1;
    *out = (struct FM_StockMenuCapabilities){0, 0};
    return 1;
}

int FM_StockMenu_root(enum FM_StockMenuRoot root, FM_StockMenuPage *page)
{
    const struct fm_menu_node *node;
    if (!page) return -1;
    *page = 0;
    if ((unsigned int)root >= FM_STOCK_MENU_ROOTS || !(node = menu(root))) return 0;
    *page = number(node);
    return *page ? 1 : -1;
}

int FM_StockMenu_modeRoot(enum FM_StockMenuRoot *root)
{
    if (!root) return -1;
    *root = *(const volatile uint32_t *)(uintptr_t)STOCK_MENU_XP5_STOCK_RECORD_MODE ==
        STOCK_MENU_XP5_STOCK_RECORD_MODE_MOVIE ? FM_STOCK_MENU_MOVIE : FM_STOCK_MENU_SHOOTING;
    return 1;
}

int FM_StockMenu_place(FM_StockMenuPlace place, FM_StockMenuRow *row)
{
    (void)place;
    if (!row) return -1;
    *row = 0;
    return 0;
}

int FM_StockMenu_rowCount(FM_StockMenuPage page, unsigned int *count)
{
    const struct fm_menu_node *node = page_node(page);
    if (!count) return -1;
    *count = rows(node);
    return node != 0;
}

int FM_StockMenu_row(FM_StockMenuPage page, unsigned int index, struct FM_StockMenuItem *item)
{
    const struct fm_menu_node *node = page_node(page);
    if (!item) return -1;
    if (index >= rows(node)) return 0;
    return describe(node, index, item);
}

int FM_StockMenu_find(FM_StockMenuRow row, struct FM_StockMenuItem *item)
{
    unsigned int raw;
    const struct fm_menu_node *node = row_node(row, &raw);
    if (!item) return -1;
    return node ? describe(node, raw, item) : 0;
}

int FM_StockMenu_rowPage(FM_StockMenuRow row, FM_StockMenuPage *page, unsigned int *index)
{
    unsigned int raw;
    if (!page || !index) return -1;
    if (!row_node(row, &raw)) return 0;
    *page = row >> 16;
    *index = raw;
    return 1;
}

int FM_StockMenu_parent(FM_StockMenuPage page, FM_StockMenuPage *parent, unsigned int *index)
{
    const struct fm_menu_node *node = page_node(page), *above;
    unsigned int raw, count;
    if (!parent || !index) return -1;
    if (!node || !(above = node->parent)) return 0;
    above = registered(above);
    count = rows(above);
    for (raw = 0; raw < count; ++raw)
        if (above->children[raw].child == node) {
            *parent = number(above);
            *index = raw;
            return *parent ? 1 : -1;
        }
    return 0;
}

int FM_StockMenu_rowByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *row)
{
    const struct fm_menu_node *node = page_node(page);
    unsigned int raw, count = rows(node);
    if (!row) return -1;
    for (raw = 0; raw < count; ++raw)
        if ((unsigned int)node->children[raw].key == key) {
            *row = page << 16 | (raw + 1);
            return 1;
        }
    return 0;
}

int FM_StockMenu_pageSetting(FM_StockMenuPage page, FM_StockSetting *setting)
{
    const struct fm_menu_node *node = page_node(page);
    if (!setting) return -1;
    if (!node) return 0;
    *setting = (FM_StockSetting)node->setting;
    return 1;
}

int FM_StockMenu_rowChoice(FM_StockMenuRow row, unsigned int *key)
{
    unsigned int raw;
    const struct fm_menu_node *node = row_node(row, &raw), *child;
    if (!key) return -1;
    if (!node || shape(child = node->children[raw].child) != CHOICES) return 0;
    *key = (unsigned int)((value_get_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_SETTING_VALUE_GET)(child->setting);
    if (child->setting == STOCK_MENU_XP5_SETTING_ISO &&
        ((iso_auto_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_ISO_AUTO)(0, (int)*key))
        *key = (unsigned int)((iso_auto_key_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_ISO_AUTO_KEY)(
            *(const volatile uint32_t *)(uintptr_t)STOCK_MENU_XP5_STOCK_RECORD_MODE);
    return 1;
}

int FM_StockMenu_rowValue(FM_StockMenuRow row, FM_StockResource *value, FM_StockResource *picture)
{
    unsigned int raw;
    const struct fm_menu_node *node = row_node(row, &raw);
    if (!value || !picture) return -1;
    if (!node) return 0;
    *value = text(field(node, raw, FIELD_VALUE));
    *picture = artwork(field(node, raw, FIELD_VALUE));
    return 1;
}

int FM_StockMenu_rowText(FM_StockMenuRow row, const char **composed)
{
    unsigned int raw;
    const struct fm_menu_node *node = row_node(row, &raw), *child;
    uintptr_t routine;
    if (!composed) return -1;
    *composed = 0;
    if (!node || !(child = node->children[raw].child)) return 0;
    switch (child->setting) {
    case STOCK_MENU_XP5_SETTING_TONE_CURVE:
    case STOCK_MENU_XP5_SETTING_TONE_CURVE_MOVIE:
        routine = STOCK_MENU_XP5_STOCK_MENU_TEXT_TONE_CURVE;
        break;
    case STOCK_MENU_XP5_SETTING_MONOCHROMATIC_COLOR:
        routine = STOCK_MENU_XP5_STOCK_MENU_TEXT_MONOCHROMATIC_COLOR;
        break;
    case STOCK_MENU_XP5_SETTING_MONOCHROMATIC_COLOR_MOVIE:
        routine = STOCK_MENU_XP5_STOCK_MENU_TEXT_MONOCHROMATIC_COLOR_MOVIE;
        break;
    default:
        return 0;
    }
    *composed = ((compose_fn)routine)((int)child->setting);
    return *composed != 0;
}

/* GRAIN EFFECT's row, as stock's IMAGE QUALITY page writes it: the page it
 * opens holds the settings SETTING_GRAIN_ROUGHNESS and SETTING_GRAIN_SIZE;
 * a roughness of STOCK_MENU_GRAIN_OFF_KEY writes the text
 * STOCK_MENU_GRAIN_OFF, roughness 0 or 1 with size 0 or 1 the artwork
 * STOCK_MENU_GRAIN_ARTWORK + 2 * roughness + size. */
int FM_StockMenu_rowSummary(FM_StockMenuRow row, FM_StockResource *summary,
                            FM_StockResource *picture)
{
    unsigned int raw, at, found = 0;
    const struct fm_menu_node *node = row_node(row, &raw), *child;
    if (!summary || !picture) return -1;
    *summary = 0;
    *picture = 0;
    if (!node || !(child = node->children[raw].child) || shape(child) != PAGE) return 0;
    for (at = 0; at < rows(child); ++at) {
        const struct fm_menu_node *setting = child->children[at].child;
        if (!setting) continue;
        found |= setting->setting == STOCK_MENU_XP5_SETTING_GRAIN_ROUGHNESS ? 1u :
            setting->setting == STOCK_MENU_XP5_SETTING_GRAIN_SIZE ? 2u : 0u;
    }
    if (found != 3u) return 0;
    const int roughness = ((value_get_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_SETTING_VALUE_GET)(
        STOCK_MENU_XP5_SETTING_GRAIN_ROUGHNESS);
    const int size = ((value_get_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_SETTING_VALUE_GET)(
        STOCK_MENU_XP5_SETTING_GRAIN_SIZE);
    if (roughness == STOCK_MENU_XP5_STOCK_MENU_GRAIN_OFF_KEY) {
        *summary = STOCK_MENU_XP5_STOCK_MENU_GRAIN_OFF;
        return 1;
    }
    if ((roughness != 0 && roughness != 1) || (size != 0 && size != 1)) return 0;
    *picture = (FM_StockResource)(STOCK_MENU_XP5_STOCK_MENU_GRAIN_ARTWORK + 2u * (unsigned int)roughness +
                                  (unsigned int)size);
    return 1;
}

/* The words STOCK_MENU_WORDS gives `resource`, or null. */
static const char *words_of(FM_StockResource resource)
{
    unsigned int at;
    if (!resource) return 0;
    for (at = 0; at + 1 < STOCK_MENU_XP5_STOCK_MENU_WORDS_COUNT; at += 2)
        if (STOCK_MENU_XP5_STOCK_MENU_WORDS[at] == resource)
            return STOCK_MENU_XP5_STOCK_MENU_WORDS[at + 1] < WORDS ? words[STOCK_MENU_XP5_STOCK_MENU_WORDS[at + 1]] : 0;
    return 0;
}

/* The short string of stock's own at `address`: up to STRING_BYTES - 1
 * printable characters and a null, inside STOCK_MENU_STRINGS..._END; or
 * null. */
enum { STRING_BYTES = 8 };
static const char *string_at(uint64_t address)
{
    const char *string = (const char *)(uintptr_t)address;
    unsigned int at;
    if (address < STOCK_MENU_XP5_STOCK_MENU_STRINGS ||
        address + STRING_BYTES > STOCK_MENU_XP5_STOCK_MENU_STRINGS_END) return 0;
    for (at = 0; at < STRING_BYTES; ++at) {
        if (!string[at]) return at ? string : 0;
        if (string[at] < ' ' || string[at] > '~') return 0;
    }
    return 0;
}

int FM_StockMenu_rowWords(FM_StockMenuRow row, const char **found)
{
    unsigned int raw;
    const struct fm_menu_node *node = row_node(row, &raw);
    if (!found) return -1;
    *found = 0;
    if (!node) return 0;
    *found = words_of(caption(node, raw));
    if (!*found) *found = words_of(artwork(field(node, raw, FIELD_VALUE)));
    if (!*found && !caption(node, raw) && !is_menu(node->parent))
        *found = string_at(field(node, raw, FIELD_LABEL));
    return *found != 0;
}

int FM_StockMenu_pictureWords(unsigned int picture, const char **found)
{
    unsigned int at;
    if (!found) return -1;
    *found = 0;
    for (at = 0; at + 1 < STOCK_MENU_XP5_STOCK_MENU_PICTURE_WORDS_COUNT; at += 2)
        if (STOCK_MENU_XP5_STOCK_MENU_PICTURE_WORDS[at] == picture &&
            STOCK_MENU_XP5_STOCK_MENU_PICTURE_WORDS[at + 1] < WORDS)
            *found = words[STOCK_MENU_XP5_STOCK_MENU_PICTURE_WORDS[at + 1]];
    return *found != 0;
}

int FM_StockMenu_tab(FM_StockMenuRow row, enum FM_StockMenuTab *tab)
{
    unsigned int raw, at;
    const struct fm_menu_node *node = row_node(row, &raw);
    if (!tab) return -1;
    *tab = FM_STOCK_MENU_TAB_NONE;
    if (!node || !is_menu(node)) return 0;
    for (at = 0; at + 1 < STOCK_MENU_XP5_STOCK_MENU_TABS_COUNT; at += 2)
        if (STOCK_MENU_XP5_STOCK_MENU_TABS[at] == (unsigned int)node->children[raw].key &&
            STOCK_MENU_XP5_STOCK_MENU_TABS[at + 1] < FM_STOCK_MENU_TABS) {
            *tab = (enum FM_StockMenuTab)STOCK_MENU_XP5_STOCK_MENU_TABS[at + 1];
            return 1;
        }
    return 0;
}

int FM_StockMenu_pageTitle(FM_StockMenuPage page, FM_StockResource *title)
{
    const struct fm_menu_node *node = page_node(page);
    if (!title) return -1;
    *title = node && rows(node) ? text(field(node, 0, FIELD_TITLE)) : 0;
    return *title != 0;
}

int FM_StockMenu_pageRows(FM_StockMenuPage page, unsigned int *count)
{
    const struct fm_menu_node *node = page_node(page);
    if (!count) return -1;
    *count = node && node->rows_per_page > 0 ? (unsigned int)node->rows_per_page : 0;
    return *count != 0;
}

int FM_StockMenu_rowHelp(FM_StockMenuRow row, FM_StockResource *help)
{
    unsigned int raw;
    const struct fm_menu_node *node = row_node(row, &raw);
    if (!help) return -1;
    if (!node) return 0;
    *help = text(field(node, raw, FIELD_HELP));
    return 1;
}

unsigned int FM_StockMenu_qCount(void) { return 0; }
unsigned int FM_StockMenu_fnCount(void) { return 0; }

int FM_StockMenu_qSetting(unsigned int slot, FM_StockSetting *setting)
{
    (void)slot;
    return setting ? 0 : -1;
}

int FM_StockMenu_qKey(unsigned int slot, unsigned int *key)
{
    (void)slot;
    return key ? 0 : -1;
}

int FM_StockMenu_qChoiceCount(unsigned int slot, unsigned int *count)
{
    (void)slot;
    return count ? 0 : -1;
}

int FM_StockMenu_qChoiceKey(unsigned int slot, unsigned int index, unsigned int *key)
{
    (void)slot;
    (void)index;
    return key ? 0 : -1;
}

int FM_StockMenu_qChoiceAllowed(unsigned int slot, unsigned int key, unsigned int *allowed)
{
    (void)slot;
    (void)key;
    return allowed ? 0 : -1;
}

int FM_StockMenu_qTileRecord(unsigned int slot, unsigned int word, FM_StockResource *resource)
{
    (void)slot;
    (void)word;
    return resource ? 0 : -1;
}

int FM_StockMenu_qRecord(FM_StockSetting setting, unsigned int key, unsigned int word, FM_StockResource *resource)
{
    (void)setting;
    (void)key;
    (void)word;
    return resource ? 0 : -1;
}

int FM_StockMenu_fnSetting(unsigned int button, FM_StockSetting *setting)
{
    (void)button;
    return setting ? 0 : -1;
}

/* Stock's menu opened at a row (../include/fm_stock_menu_aim.h).
 *
 * Stock remembers where its menu was left in stored settings of its own,
 * STOCK_MENU_POSITION, in this order: the still menu's tab (the tab row's
 * key in the menu's node) and the row on it (the row's key), the same two
 * for the movie menu, the row of SET UP that opens a page and the row on
 * that page, and the row of NETWORK/USB SETTING. Stock's routine that opens
 * its menu reads them all, with STOCK_MENU_POSITION_GET(setting, 0), into
 * its table of each page's remembered row, and opens the tab; stock records
 * them with STOCK_MENU_POSITION_STORE(setting, value, 0). Between opens the
 * position is that table: the user's walk moves it, and the settings keep
 * an older position (or none, 0) until STOCK_MENU_POSITION_SAVE(movie
 * menu?), stock's own routine, copies the table into them. So the position
 * as it is now is taken after that routine ran. With SET UP's tab remembered, stock's menu opens inside the
 * remembered page of SET UP, on its remembered row; a page of SET UP is
 * remembered only where STOCK_MENU_POSITION_PAGE(row's key, 0),
 * stock's own map of keys to its page numbers, knows the page, and answers
 * STOCK_MENU_POSITION_PAGE_NONE otherwise.
 *
 * At rest is STOCK_SETTING_SCREEN_STATE holding
 * STOCK_SETTING_SCREEN_SHOOTING: the shooting display, no menu, dialog or
 * playback open. */
typedef int (*position_get_fn)(int setting, int index);
typedef int (*position_store_fn)(int setting, int value, int index);
typedef int (*position_page_fn)(int key, int menu);
typedef void (*position_save_fn)(int movie);

enum {
    POSITION_TAB, POSITION_ROW, POSITION_MOVIE_TAB, POSITION_MOVIE_ROW,
    POSITION_SETUP_PAGE, POSITION_SETUP_ROW, POSITION_NETWORK_ROW, POSITIONS,
};

/* The key of the row of `above` that opens `node`; 0 when none does. */
static int key_of(const struct fm_menu_node *above, const struct fm_menu_node *node, unsigned int *key)
{
    unsigned int raw, count = rows(above);
    for (raw = 0; raw < count; ++raw)
        if (above->children[raw].child == node) {
            *key = (unsigned int)above->children[raw].key;
            return 1;
        }
    return 0;
}

static enum FM_StockMenuTab tab_of(unsigned int key)
{
    unsigned int at;
    for (at = 0; at + 1 < STOCK_MENU_XP5_STOCK_MENU_TABS_COUNT; at += 2)
        if (STOCK_MENU_XP5_STOCK_MENU_TABS[at] == key && STOCK_MENU_XP5_STOCK_MENU_TABS[at + 1] < FM_STOCK_MENU_TABS)
            return (enum FM_StockMenuTab)STOCK_MENU_XP5_STOCK_MENU_TABS[at + 1];
    return FM_STOCK_MENU_TAB_NONE;
}

static int movie_mode(void)
{
    return *(const volatile uint32_t *)(uintptr_t)STOCK_MENU_XP5_STOCK_RECORD_MODE ==
        STOCK_MENU_XP5_STOCK_RECORD_MODE_MOVIE;
}

static int at_rest(void)
{
    return *(const volatile uint16_t *)(uintptr_t)STOCK_MENU_XP5_STOCK_SETTING_SCREEN_STATE ==
        STOCK_MENU_XP5_STOCK_SETTING_SCREEN_SHOOTING;
}

/* Where stock's remembered position stands for row `raw` of `node`: the
 * words to write (`set`, a bit a word), 1; 0 when stock cannot be opened
 * at that row. */
static int position_of(const struct fm_menu_node *node, unsigned int raw, unsigned int words[POSITIONS],
                       unsigned int *set)
{
    const struct fm_menu_node *above = node->parent ? registered(node->parent) : 0;
    const unsigned int movie = (unsigned int)movie_mode();
    const unsigned int tab_word = movie ? POSITION_MOVIE_TAB : POSITION_TAB;
    const unsigned int key = (unsigned int)node->children[raw].key;
    unsigned int tab = 0, page = 0;
    if (STOCK_MENU_XP5_STOCK_MENU_POSITION_COUNT != POSITIONS || !above) return 0;
    if (is_menu(node) || node->children[raw].key == FM_MENU_END_KEY) return 0;
    {
        const int status = status_of(node, raw);
        if (status == 2 || status == ROW_HIDDEN) return 0;
    }
    *set = 0;
    if (is_menu(above)) {
        /* A row of a tab. */
        if (!key_of(above, node, &tab)) return 0;
        switch (tab_of(tab)) {
        case FM_STOCK_MENU_TAB_NETWORK:
            words[POSITION_NETWORK_ROW] = key;
            *set |= 1u << POSITION_NETWORK_ROW;
            break;
        case FM_STOCK_MENU_TAB_SETUP:
            /* SET UP's own rows: stock's menu opens inside the page a row
             * opens, on that page's remembered row, never on SET UP's row. */
        case FM_STOCK_MENU_TAB_NONE:
        case FM_STOCK_MENU_TAB_MY_MENU:
        case FM_STOCK_MENU_TAB_PLAYBACK:
            return 0;
        default:
            /* A tab of the mode's own menu only. */
            if (above != menu(movie ? FM_STOCK_MENU_MOVIE : FM_STOCK_MENU_SHOOTING)) return 0;
            words[movie ? POSITION_MOVIE_ROW : POSITION_ROW] = key;
            *set |= 1u << (movie ? POSITION_MOVIE_ROW : POSITION_ROW);
            break;
        }
    } else {
        /* A row of a page of SET UP's. */
        const struct fm_menu_node *top = above->parent ? registered(above->parent) : 0;
        if (!top || !is_menu(top) || !key_of(top, above, &tab) || tab_of(tab) != FM_STOCK_MENU_TAB_SETUP ||
            !key_of(above, node, &page) ||
            ((position_page_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_POSITION_PAGE)((int)page, 0) ==
                STOCK_MENU_XP5_STOCK_MENU_POSITION_PAGE_NONE)
            return 0;
        words[POSITION_SETUP_PAGE] = page;
        words[POSITION_SETUP_ROW] = key;
        *set |= 1u << POSITION_SETUP_PAGE | 1u << POSITION_SETUP_ROW;
    }
    words[tab_word] = tab;
    *set |= 1u << tab_word;
    return 1;
}

int FM_StockMenu_aimRow(FM_StockMenuRow row, FM_StockMenuRow *at)
{
    unsigned int raw, words[POSITIONS], set, depth;
    if (!at) return -1;
    *at = 0;
    for (depth = 0; depth < 8; ++depth) {
        const struct fm_menu_node *node = row_node(row, &raw);
        FM_StockMenuPage page = 0;
        unsigned int index = 0;
        if (!node) return 0;
        if (position_of(node, raw, words, &set)) {
            *at = row;
            return 1;
        }
        /* The row that opens this row's page. */
        if (FM_StockMenu_parent(row >> 16, &page, &index) != 1 || is_menu(page_node(page))) return 0;
        row = page << 16 | (index + 1);
    }
    return 0;
}

int FM_StockMenu_mark(struct FM_StockMenuMark *mark)
{
    unsigned int at;
    if (!mark) return -1;
    *mark = (struct FM_StockMenuMark){0};
    if (STOCK_MENU_XP5_STOCK_MENU_POSITION_COUNT != POSITIONS || POSITIONS > FM_STOCK_MENU_MARK_WORDS) return 0;
    for (at = 0; at < POSITIONS; ++at)
        mark->words[at] = (unsigned int)((position_get_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_POSITION_GET)(
            (int)STOCK_MENU_XP5_STOCK_MENU_POSITION[at], 0);
    mark->count = POSITIONS;
    return 1;
}

/* Stock's store for each word of `words` that `set` names and that differs
 * from `now`. */
static void store(const unsigned int words[POSITIONS], unsigned int set, const struct FM_StockMenuMark *now)
{
    unsigned int at;
    for (at = 0; at < POSITIONS; ++at)
        if (set & 1u << at && words[at] != now->words[at])
            ((position_store_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_POSITION_STORE)(
                (int)STOCK_MENU_XP5_STOCK_MENU_POSITION[at], (int)words[at], 0);
}

int FM_StockMenu_aim(FM_StockMenuRow row, struct FM_StockMenuMark *before)
{
    struct FM_StockMenuMark now;
    unsigned int raw, words[POSITIONS] = {0}, set = 0;
    const struct fm_menu_node *node = row_node(row, &raw);
    if (before) *before = (struct FM_StockMenuMark){0};
    if (!node || !position_of(node, raw, words, &set)) return 0;
    if (!at_rest()) return FM_STOCK_MENU_AIM_BUSY;
    ((position_save_fn)(uintptr_t)STOCK_MENU_XP5_STOCK_MENU_POSITION_SAVE)(movie_mode());
    if (FM_StockMenu_mark(&now) != 1) return 0;
    if (before) *before = now;
    store(words, set, &now);
    FM_StockMenu_statusNext();
    return 1;
}

int FM_StockMenu_restoreMark(const struct FM_StockMenuMark *mark)
{
    struct FM_StockMenuMark now;
    if (!mark) return -1;
    if (mark->count != POSITIONS) return 0;
    if (!at_rest()) return FM_STOCK_MENU_AIM_BUSY;
    if (FM_StockMenu_mark(&now) != 1) return 0;
    store(mark->words, (1u << POSITIONS) - 1u, &now);
    FM_StockMenu_statusNext();
    return 1;
}
