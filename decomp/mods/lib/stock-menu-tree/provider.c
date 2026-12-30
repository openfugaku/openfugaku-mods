/* Stock's catalog as a menu tree: see include/fm_stock_menu_tree.h. */
#include <stdint.h>
#include "fm_stock_menu.h"
#include "fm_stock_menu_aim.h"
#include "fm_stock_menu_pages.h"
#include "fm_stock_menu_text.h"
#include "fm_stock_menu_tree.h"
#include "fm_stock_resources.h"
#include "tree.h"

#define ROOT_ID FM_Id_make(FM_ID_STOCK_MENU_LAST, 0)

static const enum FM_StockMenuRoot menus[] = {
    FM_STOCK_MENU_SHOOTING, FM_STOCK_MENU_MOVIE, FM_STOCK_MENU_PLAYBACK, FM_STOCK_MENU_SETUP,
};
enum { MENUS = sizeof menus / sizeof menus[0] };

struct FM_StockMenuTreeState FM_StockMenuTree_state;

/* Reads of a catalog that not every one has (fm_stock_menu_text.h): asked
 * where the catalog defines them. */
int FM_StockMenu_rowWords(FM_StockMenuRow row, const char **words) __attribute__((weak));
int FM_StockMenu_rowText(FM_StockMenuRow row, const char **text) __attribute__((weak));
int FM_StockMenu_rowSummary(FM_StockMenuRow row, FM_StockResource *text,
                            FM_StockResource *artwork) __attribute__((weak));
int FM_StockMenu_pictureWords(unsigned int picture, const char **words) __attribute__((weak));
int FM_StockMenu_tab(FM_StockMenuRow row, enum FM_StockMenuTab *tab) __attribute__((weak));
int FM_StockMenu_pageTitle(FM_StockMenuPage page, FM_StockResource *title) __attribute__((weak));
int FM_StockMenu_pageRows(FM_StockMenuPage page, unsigned int *rows) __attribute__((weak));
int FM_StockMenu_aimRow(FM_StockMenuRow row, FM_StockMenuRow *at) __attribute__((weak));
int FM_StockMenu_aim(FM_StockMenuRow row, struct FM_StockMenuMark *before) __attribute__((weak));

FM_MenuId FM_StockMenuTree_pageId(FM_StockMenuPage page)
{
    return page && page < PAGE_LIMIT ? FM_Id_make((uint16_t)(FM_ID_STOCK_MENU_FIRST + page - 1), 0) : FM_MENU_NONE;
}

static FM_MenuId row_id(FM_StockMenuPage page, unsigned int index)
{
    return page && page < PAGE_LIMIT && index < 0xffffu ?
        FM_Id_make((uint16_t)(FM_ID_STOCK_MENU_FIRST + page - 1), (uint16_t)(index + 1)) : FM_MENU_NONE;
}

static FM_StockMenuPage id_page(FM_MenuId id)
{
    unsigned int number = FM_Id_number(id);
    return number >= FM_ID_STOCK_MENU_FIRST && number < FM_ID_STOCK_MENU_LAST ?
        number - FM_ID_STOCK_MENU_FIRST + 1 : 0;
}

/* Texts keep stock's pictures (FM_StockMenuTree_keepPictures). */
static int keep_pictures;

void FM_StockMenuTree_keepPictures(int keep)
{
    keep_pictures = keep != 0;
}

int FM_StockMenuTree_picturesKept(void)
{
    return keep_pictures;
}

/* `whole` (`bytes` long) without the pictures of stock's font, runs of
 * spaces as one; `glyph` (may be null) takes the first picture. While the
 * pictures are kept, they stay in the text where stock wrote them, and
 * `glyph` still names the first. */
static unsigned int words_of(const char *whole, unsigned int bytes, char *utf8, unsigned int capacity, uint32_t *glyph)
{
    unsigned int at = 0, used = 0;
    int space = 0;
    if (glyph) *glyph = 0;
    utf8[0] = 0;
    while (at < bytes) {
        unsigned char lead = (unsigned char)whole[at];
        unsigned int length = lead < 0x80 ? 1u : lead < 0xe0 ? 2u : lead < 0xf0 ? 3u : 4u;
        if (at + length > bytes) break;
        if (length == 3 && (lead == 0xee || (lead == 0xef && (unsigned char)whole[at + 1] < 0xa4))) {
            /* U+E000..U+F8FF: a picture of stock's font. The text goes on
             * without it and the first is kept apart; a picture the body
             * has letters for (a shutter type's MS) is those letters, a
             * word of its own. */
            const uint32_t picture = (uint32_t)(lead & 15u) << 12 | ((uint32_t)whole[at + 1] & 63u) << 6 |
                ((uint32_t)whole[at + 2] & 63u);
            const char *letters = 0;
            if (keep_pictures) {
                if (glyph && !*glyph) *glyph = picture;
                if (used + (unsigned int)space + length >= capacity) break;
                if (space) utf8[used++] = ' ';
                space = 0;
                while (length--) utf8[used++] = whole[at++];
                continue;
            }
            if (FM_StockMenu_pictureWords && FM_StockMenu_pictureWords(picture, &letters) == 1 && letters) {
                unsigned int count = 0;
                while (letters[count]) ++count;
                if (used + 1u + count >= capacity) break;
                if (used) utf8[used++] = ' ';
                while (*letters) utf8[used++] = *letters++;
                space = 1;
                at += length;
                continue;
            }
            if (glyph && !*glyph) *glyph = picture;
            space = used != 0;
        } else if (lead == ' ') {
            space = used != 0;
        } else {
            if (used + (unsigned int)space + length >= capacity) break;
            if (space) utf8[used++] = ' ';
            space = 0;
            while (length--) utf8[used++] = whole[at++];
            continue;
        }
        at += length;
    }
    utf8[used] = 0;
    return used;
}

unsigned int FM_StockMenuTree_text(FM_StockResource resource, char *utf8, unsigned int capacity, uint32_t *glyph)
{
    char whole[TEXT_BYTES];
    unsigned int bytes = 0;
    if (glyph) *glyph = 0;
    utf8[0] = 0;
    if (!resource) return 0;
    ++FM_StockMenuTree_state.texts;
    if (FM_StockResources_text(resource, whole, sizeof whole, &bytes) != 1) return 0;
    return words_of(whole, bytes, utf8, capacity, glyph);
}

void FM_StockMenuTree_setName(struct FM_Text *out, const struct FM_StockMenuItem *item, uint32_t *glyph)
{
    const char *words = 0;
    unsigned int bytes = 0;
    if (!keep_pictures && FM_StockMenu_rowWords && FM_StockMenu_rowWords(item->id, &words) == 1 && words) {
        /* The body's own words for a name stock writes with pictures; the
         * first picture of stock's name stays the row's icon. */
        if (glyph) (void)FM_StockMenuTree_text(item->caption, out->utf8, sizeof out->utf8, glyph);
        while (words[bytes]) ++bytes;
        out->resource = 0;
        (void)words_of(words, bytes, out->utf8, sizeof out->utf8, 0);
        return;
    }
    FM_StockMenuTree_setText(out, item->caption, glyph);
}

void FM_StockMenuTree_setText(struct FM_Text *out, FM_StockResource resource, uint32_t *glyph)
{
    if (FM_StockMenuTree_text(resource, out->utf8, sizeof out->utf8, glyph)) out->resource = resource;
}

/* Nonzero when row `index` of `page` is where the page it opens sits. */
static int owns_page(FM_StockMenuPage page, unsigned int index, FM_StockMenuPage child)
{
    FM_StockMenuPage parent = 0;
    unsigned int at = 0;
    return FM_StockMenu_parent(child, &parent, &at) == 1 && parent == page && at == index;
}

/* The row an id names: its page, place and catalog item. A row that is
 * where a page sits is named by the page's id only. */
int FM_StockMenuTree_row(FM_MenuId id, struct FM_StockMenuItem *item)
{
    FM_StockMenuPage page = id_page(id);
    unsigned int index = FM_Id_item(id);
    if (!page || !index || FM_StockMenu_row(page, index - 1, item) != 1) return 0;
    return !(item->kind == FM_STOCK_MENU_PAGE && owns_page(page, index - 1, item->child));
}

enum FM_MenuStatus FM_StockMenuTree_status(const struct FM_StockMenuItem *item)
{
    return !item->listed || item->status == 3 ? FM_MenuStatus_HIDDEN :
        item->status == 2 ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

int FM_StockMenuTree_isGroup(const struct FM_StockMenuItem *choice)
{
    return !choice->caption && !choice->artwork && choice->child;
}

int FM_StockMenuTree_innerByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *inner, unsigned int *group)
{
    struct FM_StockMenuItem choice;
    unsigned int at;
    for (at = 0; FM_StockMenu_row(page, at, &choice) == 1; ++at)
        if (FM_StockMenuTree_isGroup(&choice) && FM_StockMenu_rowByKey(choice.child, key, inner) == 1) {
            *group = choice.key;
            return 1;
        }
    return 0;
}

static void set_label(const struct FM_StockMenuItem *item, struct FM_MenuNode *out)
{
    uint32_t glyph = 0;
    FM_StockMenuTree_setName(&out->label, item, &glyph);
    /* A kept picture is drawn in the name, not again as its icon. */
    if (glyph && !keep_pictures) {
        out->icon.kind = FM_IconKind_GLYPH;
        out->icon.value = glyph;
    }
    out->status = FM_StockMenuTree_status(item);
}

/* Nonzero when UTF-8 `at` begins with a picture of stock's font (a
 * private-use character). */
static int is_picture(const char *at)
{
    const unsigned char lead = (unsigned char)at[0];
    return lead == 0xee || (lead == 0xef && (unsigned char)at[1] < 0xa4);
}

/* While the pictures are kept: the pictures `choice`'s name begins with,
 * as `out`'s value (1), where words follow them: words that say what the
 * picture says (DR100 100%, ALL ALL), or the second half of a name whose
 * picture is the first (PROVIA/STANDARD: the logo alone, which fits stock's
 * value column, where stock draws the film's short artwork). A name of
 * pictures only and one without any write nothing (0). */
static int keep_leading_pictures(const struct FM_StockMenuItem *choice, struct FM_MenuNode *out)
{
    struct FM_Text name = {0};
    unsigned int used = 0, rest;
    FM_StockMenuTree_setText(&name, choice->caption, 0);
    while (used + 3u < sizeof out->value.utf8 && is_picture(name.utf8 + used)) used += 3u;
    for (rest = used; name.utf8[rest] == ' '; ++rest) {}
    if (!used || !name.utf8[rest] || is_picture(name.utf8 + rest))
        return 0;
    for (out->value.utf8[used] = 0; used--;) out->value.utf8[used] = name.utf8[used];
    out->value.resource = 0;
    return 1;
}

/* What stock writes beside setting row `item`: the value of the choice in
 * use, or of the choice in use of the page that choice stands for. Where
 * stock writes it as a picture (an artwork, or pictures of its font only),
 * the picture is the value's icon and the value's text is the choice's
 * name in words: stock's own name of the choice, or the body's words for a
 * name that is pictures too (none for a choice without any name). */
static void set_value(const struct FM_StockMenuItem *item, struct FM_MenuNode *out)
{
    struct FM_StockMenuItem row = *item, choice;
    unsigned int depth, key;
    out->value.resource = FM_TEXT_EMPTY;
    for (depth = 0; depth < 2; ++depth) {
        FM_StockMenuRow chosen = 0;
        FM_StockResource text = 0, artwork = 0;
        uint32_t glyph = 0;
        unsigned int group = 0;
        if (FM_StockMenu_rowChoice(row.id, &key) != 1) return;
        /* A key no choice has: the key of a choice inside one that stands
         * for a list of its own (stock answers ACROS+Ye's for FILM
         * SIMULATION), or a key stock's menu maps itself, whose value is not
         * known here. */
        if (FM_StockMenu_rowByKey(row.child, key, &chosen) != 1 &&
            (depth || !FM_StockMenuTree_innerByKey(row.child, key, &chosen, &group)))
            return;
        if (FM_StockMenu_rowValue(chosen, &text, &artwork) != 1 || FM_StockMenu_find(chosen, &choice) != 1) return;
        if (text) {
            FM_StockMenuTree_setText(&out->value, text, &glyph);
            if (out->value.utf8[0]) return;
        } else if (!artwork && FM_StockMenuTree_isGroup(&choice)) {
            row = choice;
            continue;
        }
        if (artwork && keep_pictures && keep_leading_pictures(&choice, out)) {
            /* Stock draws a picture there; its font has the choice's own
             * pictures, which stand for it alone (AF MODE's ALL, DR100),
             * without the words that follow them in the choice's name. */
            out->value_icon.kind = FM_IconKind_ARTWORK;
            out->value_icon.value = artwork;
            return;
        }
        if (artwork) {
            out->value_icon.kind = FM_IconKind_ARTWORK;
            out->value_icon.value = artwork;
        } else if (glyph) {
            /* A value that is one picture of stock's font (IS MODE). */
            out->value_icon.kind = FM_IconKind_GLYPH;
            out->value_icon.value = glyph;
        }
        FM_StockMenuTree_setName(&out->value, &choice, 0);
        out->value.resource = out->value.utf8[0] ? 0 : FM_TEXT_EMPTY;
        return;
    }
}

/* What stock composes itself beside a setting it draws a screen for (TONE
 * CURVE's "H 0  S 0"), where the catalog can ask stock for it. */
static void set_composed(const struct FM_StockMenuItem *item, struct FM_MenuNode *out)
{
    const char *composed = 0;
    unsigned int bytes = 0;
    if (!FM_StockMenu_rowText || FM_StockMenu_rowText(item->id, &composed) != 1 || !composed) return;
    /* Stock's own text, as stock spaces it. */
    while (composed[bytes] && bytes + 1 < sizeof out->value.utf8) {
        out->value.utf8[bytes] = composed[bytes];
        ++bytes;
    }
    out->value.utf8[bytes] = 0;
    if (bytes) out->value.resource = 0;
}

/* What stock writes beside the row that opens a page, where its page code
 * picks it from the page's settings (GRAIN EFFECT's OFF). */
static void set_summary(const struct FM_StockMenuItem *item, struct FM_MenuNode *out)
{
    FM_StockResource text = 0, artwork = 0;
    uint32_t glyph = 0;
    if (!FM_StockMenu_rowSummary || FM_StockMenu_rowSummary(item->id, &text, &artwork) != 1) return;
    if (text) {
        FM_StockMenuTree_setText(&out->value, text, &glyph);
    } else if (artwork) {
        out->value_icon.kind = FM_IconKind_ARTWORK;
        out->value_icon.value = artwork;
    }
}

/* The title stock writes above page `page`, where it is not the label of
 * the row that opens it (SOUND SET-UP opens SOUND SETTING). */
static void set_title(FM_StockMenuPage page, struct FM_MenuNode *out)
{
    FM_StockResource title = 0;
    unsigned int at = 0;
    if (!FM_StockMenu_pageTitle || FM_StockMenu_pageTitle(page, &title) != 1) return;
    FM_StockMenuTree_setText(&out->title, title, 0);
    while (out->title.utf8[at] && out->title.utf8[at] == out->label.utf8[at]) ++at;
    if (out->title.utf8[at] == out->label.utf8[at]) {
        out->title.utf8[0] = 0;
        out->title.resource = 0;
    }
}

enum FM_Result FM_StockMenuTree_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    struct FM_StockMenuItem item;
    FM_StockMenuPage page = id_page(id), parent = 0;
    unsigned int at, count = 0;
    *out = (struct FM_MenuNode){.id = id, .action = FM_ACTION_NONE, .target = FM_MENU_NONE};
    ++FM_StockMenuTree_state.nodes;
    if (id == ROOT_ID) {
        out->kind = FM_MenuKind_PAGE;
        for (at = 0; at < MENUS; ++at) out->child_count += FM_StockMenu_root(menus[at], &page) == 1;
        return FM_Result_DONE;
    }
    if (!FM_Id_item(id)) {
        if (FM_StockMenu_rowCount(page, &count) != 1) goto refused;
        out->kind = FM_MenuKind_PAGE;
        out->child_count = (int)count;
        if (FM_StockMenu_parent(page, &parent, &at) == 1 && FM_StockMenu_row(parent, at, &item) == 1) {
            set_label(&item, out);
            set_summary(&item, out);
        }
        set_title(page, out);
        return FM_Result_DONE;
    }
    if (!FM_StockMenuTree_row(id, &item)) goto refused;
    set_label(&item, out);
    if (item.kind == FM_STOCK_MENU_PAGE) {
        out->kind = FM_MenuKind_LINK;
        out->target = FM_StockMenuTree_pageId(item.child);
        return FM_Result_DONE;
    }
    out->action = id;
    if (item.kind != FM_STOCK_MENU_SETTING) {
        out->kind = FM_MenuKind_COMMAND;
        return FM_Result_DONE;
    }
    out->kind = FM_MenuKind_VALUE;
    if (item.child) {
        set_value(&item, out);
    } else {
        out->opens = 1;
        set_composed(&item, out);
    }
    return FM_Result_DONE;
refused:
    ++FM_StockMenuTree_state.refused;
    return FM_Result_REJECTED;
}

FM_MenuId FM_StockMenuTree_getChildId(FM_MenuId parent, int index)
{
    struct FM_StockMenuItem item;
    FM_StockMenuPage page = 0;
    unsigned int at;
    if (index < 0) return FM_MENU_NONE;
    if (parent == ROOT_ID) {
        for (at = 0; at < MENUS; ++at)
            if (FM_StockMenu_root(menus[at], &page) == 1 && !index--) return FM_StockMenuTree_pageId(page);
        return FM_MENU_NONE;
    }
    page = id_page(parent);
    if (FM_Id_item(parent) || FM_StockMenu_row(page, (unsigned int)index, &item) != 1) return FM_MENU_NONE;
    if (item.kind == FM_STOCK_MENU_PAGE && owns_page(page, (unsigned int)index, item.child))
        return FM_StockMenuTree_pageId(item.child);
    return row_id(page, (unsigned int)index);
}

FM_MenuId FM_StockMenuTree_getParentId(FM_MenuId id)
{
    struct FM_StockMenuItem item;
    FM_StockMenuPage page = id_page(id), parent = 0;
    unsigned int at, count;
    if (id == ROOT_ID) return FM_MENU_NONE;
    if (FM_Id_item(id)) return FM_StockMenuTree_row(id, &item) ? FM_StockMenuTree_pageId(page) : FM_MENU_NONE;
    if (FM_StockMenu_rowCount(page, &count) != 1) return FM_MENU_NONE;
    return FM_StockMenu_parent(page, &parent, &at) == 1 ? FM_StockMenuTree_pageId(parent) : ROOT_ID;
}

FM_MenuId FM_StockMenuTree_getRootId(void)
{
    return ROOT_ID;
}

/* Listed rows of `page` before row `index`, and in all. */
static unsigned int listed_before(FM_StockMenuPage page, unsigned int index, unsigned int *all)
{
    struct FM_StockMenuItem item;
    unsigned int at, before = 0;
    *all = 0;
    for (at = 0; FM_StockMenu_row(page, at, &item) == 1; ++at) {
        if (!item.listed || item.status == 3) continue;
        before += at < index;
        ++*all;
    }
    return before;
}

static uint32_t screens(unsigned int rows, unsigned int page_rows)
{
    return page_rows ? (rows + page_rows - 1) / page_rows : 0;
}

int FM_StockMenuTree_tab(FM_MenuId id, struct FM_StockMenuTreeTab *out)
{
    struct FM_StockMenuItem item;
    FM_StockMenuPage page = id_page(id), parent = 0, root = 0;
    unsigned int at = 0, count = 0, menu, all = 0;
    enum FM_StockMenuTab tab = FM_STOCK_MENU_TAB_NONE;
    FM_StockResource title = 0;
    if (!out) return -1;
    *out = (struct FM_StockMenuTreeTab){.menu = FM_STOCK_MENU_ROOTS};
    if (!page || FM_Id_item(id) || FM_StockMenu_rowCount(page, &count) != 1) return 0;
    (void)listed_before(page, 0, &all);
    out->rows = all;
    if (FM_StockMenu_pageRows && FM_StockMenu_pageRows(page, &count) == 1) out->page_rows = count;
    out->pages = screens(out->rows, out->page_rows);
    if (FM_StockMenu_pageTitle && FM_StockMenu_pageTitle(page, &title) == 1)
        FM_StockMenuTree_setText(&out->title, title, &out->glyph);
    if (FM_StockMenu_parent(page, &parent, &at) != 1 || FM_StockMenu_row(parent, at, &item) != 1) return 1;
    for (menu = 0; menu < MENUS; ++menu)
        if (FM_StockMenu_root(menus[menu], &root) == 1 && root == parent) {
            out->menu = menus[menu];
            out->dimmed = item.status == 2;
            if (FM_StockMenu_tab && FM_StockMenu_tab(item.id, &tab) == 1) out->identity = tab;
            if (!out->glyph) {
                /* A tab without a title of its own (MY MENU) keeps its
                 * caption's picture, if any. */
                struct FM_Text caption = {0};
                FM_StockMenuTree_setText(&caption, item.caption, &out->glyph);
            }
        }
    return 1;
}

int FM_StockMenuTree_rowScreen(FM_MenuId id, uint32_t *screen, uint32_t *count)
{
    struct FM_StockMenuItem item;
    FM_StockMenuPage page = id_page(id);
    unsigned int index = FM_Id_item(id), rows = 0, all = 0, before;
    if (!screen || !count) return -1;
    *screen = *count = 0;
    if (!index) {
        /* A page's id names the row that opens it. */
        if (FM_StockMenu_rowCount(page, &rows) != 1 || FM_StockMenu_parent(page, &page, &index) != 1) return 0;
        ++index;
    }
    if (!page || FM_StockMenu_row(page, index - 1, &item) != 1 || !item.listed || item.status == 3) return 0;
    if (!FM_StockMenu_pageRows || FM_StockMenu_pageRows(page, &rows) != 1 || !rows) return 0;
    before = listed_before(page, index - 1, &all);
    *screen = before / rows;
    *count = screens(all, rows);
    return 1;
}

int FM_StockMenuTree_openStockAt(FM_MenuId id, FM_MenuId *at, struct FM_StockMenuMark *before)
{
    FM_StockMenuPage page = id_page(id), parent = 0;
    FM_StockMenuRow row, aimed = 0;
    unsigned int index = FM_Id_item(id);
    int answer;
    if (at) *at = FM_MENU_NONE;
    if (before) before->count = 0;
    if (!page || !FM_StockMenu_aimRow || !FM_StockMenu_aim) return 0;
    /* A page's id: the row that opens it. */
    if (!index) {
        if (FM_StockMenu_parent(page, &parent, &index) != 1) return 0;
        page = parent;
        ++index;
    }
    row = (FM_StockMenuRow)page << 16 | index;
    if (FM_StockMenu_aimRow(row, &aimed) != 1) return 0;
    answer = FM_StockMenu_aim(aimed, before);
    if (answer == 1 && at) {
        struct FM_StockMenuItem item;
        FM_MenuId named = row_id(aimed >> 16, (aimed & 0xffffu) - 1);
        /* A row that is where a page sits is named by the page's id. */
        *at = FM_StockMenuTree_row(named, &item) ? named :
            FM_StockMenu_row(aimed >> 16, (aimed & 0xffffu) - 1, &item) == 1 ? FM_StockMenuTree_pageId(item.child) :
                                                                              FM_MENU_NONE;
    }
    return answer;
}

void FM_StockMenuTree_boot(void)
{
    FM_Action_registerProvider(FM_StockMenuTree_actions(), FM_ID_STOCK_MENU_FIRST, FM_ID_STOCK_MENU_LAST);
}
