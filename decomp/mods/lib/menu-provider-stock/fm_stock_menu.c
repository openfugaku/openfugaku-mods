/* The camera's menus as a menu tree. Every answer is read from the menu
 * tables when asked, through lib/menu/rows; nothing here keeps a copy, only
 * what the menu reads again each time it opens. */
#include "fm_stock_menu_native.h"
#include "fm_menu_body.h"
#include "fm_projection.h"
#include "fujimod_actions.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "x70_bitmaps.h"
#include "x70_resources.h"
#include "fm_stock_resources.h"
#include <string.h>

#define ROW_LIMIT 1000u
#define PAGE_LIMIT 160
#define PRESENTED_LIMIT 4 /* mod pages open at once, one inside another */
#define ROOT FM_Id_make(FM_ID_STOCK_MENU_FIRST, 0)

/* The top-level menus, in the order stock's tab rail shows them: the menu
 * of the camera's mode (shooting or playback; the other reads hidden), then
 * SET-UP. */
static const FM_StockMenuPlace tops[] = {FM_STOCK_MENU_PLACE_SHOOTING, FM_STOCK_MENU_PLACE_PLAYBACK, FM_STOCK_MENU_PLACE_SETUP};
#define TOPS ((int)(sizeof tops / sizeof tops[0]))

/* A page's number names its place here: a page that is no anchor takes the
 * next number the first time it is named, and tools read a number back
 * through this table. Tools read both; nothing else writes them. */
const struct x70_menu_node *FM_StockMenu_pages[PAGE_LIMIT];
unsigned int FM_StockMenu_pageCount;

/* Each top-level menu's title and tab artwork, read from stock's tab rail
 * when the menu opens: reading the rail counts every row of the menu. */
static struct {
    unsigned int title, artwork;
    unsigned char read;
} topLooks[sizeof tops / sizeof tops[0]];

/* The link read last, and what it showed: see FM_MenuBody_getNode. */
static struct {
    const struct x70_menu_node *page;
    struct FM_Text label;
    struct FM_Icon icon;
} linked;

/* A body that names no views has every row drawn the standard way. */
__attribute__((weak))
void FM_StockMenu_views(const struct x70_menu_row *row, struct FM_MenuNode *node)
{
    (void)row;
    (void)node;
}

/* A body without an anchor mapping has no top-level menus. */
__attribute__((weak))
const struct x70_menu_node *FM_StockMenu_anchor(FM_StockMenuPlace place)
{
    (void)place;
    return 0;
}

__attribute__((weak))
int FM_StockMenu_anchorKey(FM_StockMenuPlace place, const struct x70_menu_node **page,
                           unsigned int *key)
{
    (void)place;
    (void)page;
    (void)key;
    return 0;
}

/* A body without a mode policy shows every top-level menu. */
__attribute__((weak))
int FM_StockMenu_topHidden(FM_StockMenuPlace place)
{
    (void)place;
    return 0;
}

/* The places found to name no node since the menu opened: a row this body's
 * table lacks, or a command row that opens nothing. Finding that walks the
 * row's whole page, and reading the menu asks every place for each row it
 * names. While the menu is open stock's tables hold still (the placement
 * holds then too, fm_mod_menu.c), so such a place is not asked again until
 * the menu next opens; while it is closed every place is asked. */
static unsigned char nodeless[(FM_STOCK_MENU_PLACE_COUNT + 7) / 8];
static unsigned char menuOpen;

static const struct x70_menu_node *FM_StockMenu_placeNode(unsigned int place)
{
    const struct x70_menu_node *node;
    const unsigned char bit = (unsigned char)(1u << (place & 7u));
    if (menuOpen && (nodeless[place >> 3] & bit)) return 0;
    node = FM_StockMenu_anchor((FM_StockMenuPlace)place);
    if (menuOpen && !node) nodeless[place >> 3] |= bit;
    return node;
}

static const struct x70_menu_node *FM_StockMenu_pageAt(FM_MenuId id)
{
    unsigned int number = FM_Id_number(id);
    int index = (int)number - (int)FM_ID_STOCK_MENU_FIRST - 1;
    if (number >= FM_ID_ANCHOR_FIRST && number < FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_COUNT - 1u)
        return FM_StockMenu_placeNode(number - FM_ID_ANCHOR_FIRST + 1);
    return index >= 0 && index < (int)FM_StockMenu_pageCount ?
        FM_StockMenu_pages[index] : 0;
}

/* The anchor id naming `node`, or none. */
static FM_MenuId FM_StockMenu_anchorId(const struct x70_menu_node *node)
{
    int index;
    if (!node) return FM_MENU_NONE;
    for (index = 0; index < (int)FM_STOCK_MENU_PLACE_COUNT; ++index)
        if (FM_StockMenu_placeNode((unsigned int)index) == node)
            return FM_Menu_placeId((unsigned int)index);
    return FM_MENU_NONE;
}

/* A page's id: its anchor's, or a number given to its table on first use. */
static FM_MenuId FM_StockMenu_pageId(const struct x70_menu_node *node)
{
    FM_MenuId anchor;
    int index;
    if (!node) return FM_MENU_NONE;
    anchor = FM_StockMenu_anchorId(node);
    if (anchor != FM_MENU_NONE) return anchor;
    for (index = 0; index < (int)FM_StockMenu_pageCount; ++index)
        if (FM_StockMenu_pages[index] == node) break;
    if (index == (int)FM_StockMenu_pageCount) {
        if (FM_StockMenu_pageCount == PAGE_LIMIT) return FM_MENU_NONE;
        FM_StockMenu_pages[FM_StockMenu_pageCount++] = node;
    }
    return FM_Id_make((uint16_t)(FM_ID_STOCK_MENU_FIRST + 1 + index), 0);
}

/* Top-level menu `index` of the ones the body has, or null past the last. */
static const struct x70_menu_node *FM_StockMenu_top(int index)
{
    int at;
    for (at = 0; at < TOPS; ++at) {
        const struct x70_menu_node *node = FM_StockMenu_anchor(tops[at]);
        if (node && index-- == 0) return node;
    }
    return 0;
}

static int FM_StockMenu_topCount(void)
{
    int count = 0;
    while (FM_StockMenu_top(count)) ++count;
    return count;
}

static int FM_StockMenu_isTop(const struct x70_menu_node *node)
{
    int index;
    for (index = 0; index < TOPS; ++index)
        if (node && FM_StockMenu_anchor(tops[index]) == node) return 1;
    return 0;
}

static int FM_StockMenu_topIsHidden(const struct x70_menu_node *node)
{
    int index;
    for (index = 0; index < TOPS; ++index)
        if (node && FM_StockMenu_anchor(tops[index]) == node)
            return FM_StockMenu_topHidden(tops[index]);
    return 0;
}

/* A table the provider can walk: both its arrays address words. A row table
 * the menu build never wrote keeps whatever its slot held (HIDE FILMS' page
 * held 1), so an unaligned pointer is no table at all: scanning it ran to
 * ROW_LIMIT and handed the classifier a record word as a node. */
static int FM_StockMenu_readable(const struct x70_menu_node *node)
{
    return node && node->children_18 && node->records_1c &&
        !((uintptr_t)node->children_18 & 3u) && !((uintptr_t)node->records_1c & 3u);
}

FM_MenuId FM_StockMenu_optionPage(const struct x70_menu_node *options, unsigned int key)
{
    unsigned int raw, count = x70_menu_node_raw_count(options);
    for (raw = 0; raw < count; ++raw) {
        const struct x70_menu_node *child = options->children_18[raw].node;
        if ((unsigned int)options->children_18[raw].key == key)
            return FM_StockMenu_readable(child) ? FM_StockMenu_rowId(options, raw) : 0;
    }
    return 0;
}

static int FM_StockMenu_tableEnd(const struct x70_menu_node *node, unsigned int raw)
{
    return node->children_18[raw].key == (int)X70_MENU_CHILD_END_KEY &&
        !node->children_18[raw].node;
}

static int FM_StockMenu_rowTotal(const struct x70_menu_node *node)
{
    return (int)x70_menu_node_raw_count(node);
}

/* Whether the table has a row `raw`, without counting past it. */
static int FM_StockMenu_hasRow(const struct x70_menu_node *node, int raw)
{
    return raw >= 0 && (unsigned int)raw < x70_menu_node_raw_count(node);
}

/* A command such as WIRELESS COMMUNICATION has a key and record but no
 * child node. Its anchor is resolved against the current table by key. */
static int FM_StockMenu_keyRow(FM_MenuId id, const struct x70_menu_node **parent,
                               unsigned int *raw)
{
    unsigned int number = FM_Id_number(id), key, count, index;
    if (FM_Id_item(id) || number < FM_ID_ANCHOR_FIRST ||
        number >= FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_COUNT - 1u ||
        !FM_StockMenu_anchorKey((FM_StockMenuPlace)(number - FM_ID_ANCHOR_FIRST + 1), parent, &key))
        return 0;
    count = (unsigned int)FM_StockMenu_rowTotal(*parent);
    for (index = 0; index < count; ++index) {
        const struct x70_menu_child *child = &(*parent)->children_18[index];
        if ((unsigned int)child->key == key && !child->node) {
            *raw = index;
            return 1;
        }
    }
    return 0;
}

static FM_MenuId FM_StockMenu_keyAnchor(const struct x70_menu_node *node, unsigned int key)
{
    const struct x70_menu_node *page;
    unsigned int candidate;
    int index;
    for (index = 0; index < (int)FM_STOCK_MENU_PLACE_COUNT; ++index)
        if (FM_StockMenu_anchorKey((unsigned int)index, &page, &candidate) &&
            page == node && candidate == key)
            return FM_Menu_placeId((unsigned int)index);
    return FM_MENU_NONE;
}

/* Read row `raw` of `node`, as x70_menu_node_raw_row does, except a row the
 * build wrote for a node of the menu tree: its record's functions ask the
 * tree, and reading it through lib/menu from here would ask the tree again
 * without end. Such a row keeps its place, hidden, and names its record. */
static int FM_StockMenu_rawRow(const struct x70_menu_node *node, unsigned int raw,
                               struct x70_menu_row *row)
{
    const struct x70_menu_item *item;
    if (!FM_StockMenu_hasRow(node, (int)raw)) return -1;
    item = x70_menu_row_item(node, raw);
    if (!item || !item->tree_node) return x70_menu_node_raw_row(node, raw, row);
    memset(row, 0, sizeof *row);
    row->parent = node;
    row->child = row->node = node->children_18[raw].node;
    row->item = item;
    row->key = (unsigned int)node->children_18[raw].key;
    row->raw = (unsigned short)raw;
    row->kind = item->page ? X70_MENU_ROW_PAGE : X70_MENU_ROW_VALUE;
    row->status = 3;
    return 0;
}

/* The first row of `parent` that opens `node`, or -1. */
static int FM_StockMenu_rowOpening(const struct x70_menu_node *parent, const struct x70_menu_node *node)
{
    unsigned int raw;
    if (!FM_StockMenu_readable(parent)) return -1;
    for (raw = 0; raw < ROW_LIMIT && !FM_StockMenu_tableEnd(parent, raw); ++raw)
        if (parent->children_18[raw].node == node) return (int)raw;
    return -1;
}

/* A row that opens a list of rows, shown or hidden. */
static int FM_StockMenu_opensPage(const struct x70_menu_row *row, int shown)
{
    return shown >= 0 && FM_StockMenu_readable(row->node) &&
        (row->kind == X70_MENU_ROW_PAGE || row->kind == X70_MENU_ROW_CHECKLIST ||
         row->kind == X70_MENU_ROW_ACTIONS);
}

/* Stock records one parent in each table. The first row of that parent that
 * holds the table owns it. Any other row that opens it is a link, and so is
 * a row that opens a page other than the table it holds (a mod page reached
 * through its opener rows). */
static int FM_StockMenu_owns(const struct x70_menu_row *row)
{
    return row->node && row->node == row->child && row->node->parent_14 == row->parent &&
        !FM_StockMenu_isTop(row->node) && FM_StockMenu_rowOpening(row->parent, row->node) == (int)row->raw;
}

/* Copy as much of `text` as fits, ending on a whole character. */
static void FM_StockMenu_copyText(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    if (!text) return;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

/* The first code point of UTF-8 `text`, or 0. */
static unsigned int FM_StockMenu_firstCode(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    if (s[0] < 0x80u) return s[0];
    if ((s[0] & 0xe0u) == 0xc0u && s[1]) return (s[0] & 0x1fu) << 6 | (s[1] & 0x3fu);
    if ((s[0] & 0xf0u) == 0xe0u && s[1] && s[2])
        return (s[0] & 0x0fu) << 12 | (s[1] & 0x3fu) << 6 | (s[2] & 0x3fu);
    return 0;
}

/* Stock text for a stock handle. A mod text resource keeps lib/resources'
 * own path; only stock handles are resolved here. */
static const char *FM_StockMenu_stockText(unsigned int resource)
{
    static char text[385];
    unsigned int bytes = 0;
    if (FM_StockResources_text(resource, text, sizeof text, &bytes) != 1) return "";
    return text;
}

/* Stock text encodes ASCII as private glyphs 0xe100 + byte; those are
 * characters, not icons. */
static int FM_StockMenu_textIcon(unsigned int code)
{
    return code >= 0xe000u && code <= 0xf8ffu && (code < 0xe100u || code > 0xe1ffu);
}

static const char *FM_StockMenu_caption(unsigned int resource, int omit_icon)
{
    const char *text;
    if (x70_text_id(resource)) return x70_resource_caption(resource, omit_icon);
    text = FM_StockMenu_stockText(resource);
    if (omit_icon) {
        unsigned int code = FM_StockMenu_firstCode(text);
        if (FM_StockMenu_textIcon(code)) text += code <= 0xffffu ? 3 : 4;
    }
    return text;
}

/* A resource's artwork handle: its own 0xff...... id, a native glyph, or
 * the glyph a mod or stock caption begins with. */
static unsigned int FM_StockMenu_resourceArtwork(unsigned int resource)
{
    unsigned int code;
    if (!resource) return 0;
    if (FM_StockMenu_textIcon(resource)) return resource;
    if ((resource & 0xffff0000u) == 0xff000000u) return resource;
    code = FM_StockMenu_firstCode(x70_text_id(resource) ? x70_resource_caption(resource, 0) :
                                  FM_StockMenu_stockText(resource));
    return FM_StockMenu_textIcon(code) ? code : 0;
}

/* A stock row relabeled with a lib/resources text resource keeps that
 * resource's icon: the bitmap bound to it or its own icon resource, else the
 * glyph its text begins with (HIGH ISO NR and TONE CURVE name a stock glyph
 * that way). MenuRows draws a glyph as a glyph and anything else as artwork. */
static void FM_StockMenu_resourceIcon(unsigned int resource, struct FM_MenuNode *out)
{
    const struct x70_bitmap_text_icon *binding = x70_bitmap_text_icon(resource);
    struct x70_text_view view;
    const struct x70_text_resource *text = x70_text_view(resource, &view);
    unsigned int icon;
    if (!text) return;
    icon = binding ? binding->bitmap_id : text->icon;
    /* An icon resource may be a stock caption's id (HIGH ISO NR names 0x43f):
     * stock draws the glyph that caption carries. */
    if (icon && !x70_bitmap_resource(icon)) icon = FM_StockMenu_resourceArtwork(icon);
    if (!icon) icon = FM_StockMenu_resourceArtwork(resource);
    if (!icon) return;
    if (icon >= 0xf000u && icon <= 0xfaffu) {
        out->icon.kind = FM_IconKind_GLYPH;
        out->icon.value = icon;
    } else {
        out->icon.kind = FM_IconKind_ARTWORK;
        out->icon.value = icon;
    }
}

/* Stock's text for a row begins with the row's icon glyph. The label is the
 * text after it, and the glyph is the node's icon. A glyph followed by a
 * space is a word of the label (the instax logo of PRINTER CONNECTION
 * SETTING), drawn inline as stock draws it. */
static void FM_StockMenu_stockLabel(unsigned int resource, struct FM_MenuNode *out)
{
    const char *whole = FM_StockMenu_caption(resource, 0);
    const unsigned int first = whole ? FM_StockMenu_firstCode(whole) : 0;
    const unsigned int length = whole ? (unsigned int)strlen(whole) : 0;
    const char *text = FM_StockMenu_caption(resource, 1);
    out->label.resource = resource;
    if (text && text[0] == ' ') {
        FM_StockMenu_copyText(&out->label, whole);
        return;
    }
    FM_StockMenu_copyText(&out->label, text);
    if (text && strlen(text) < length && first >= 0x80u) {
        out->icon.kind = FM_IconKind_GLYPH;
        out->icon.value = first;
    }
    if (out->icon.kind == FM_IconKind_NONE) FM_StockMenu_resourceIcon(resource, out);
}

/* Option `key` of the choice table `table` is listed, and its record names
 * neither text nor artwork: stock draws it itself. */
static int FM_StockMenu_pictured(const struct x70_menu_node *table, unsigned int key)
{
    char caption[4];
    if (!table || !table->children_18 || !table->records_1c ||
        x70_menu_node_option_shown(table, key) < 0 || x70_menu_node_option_artwork(table, key))
        return 0;
    x70_menu_node_option_caption(table, key, 0, caption, sizeof caption);
    return !caption[0];
}

/* What one of stock's own rows shows beside its label: the compact form
 * of the option it holds, which is not the option's caption in its list. */
static void FM_StockMenu_nodeValue(const struct x70_menu_row *row, FM_ActionId action,
                                  struct FM_Text *out)
{
    unsigned int current, resource;
    /* The setting's value alone: a page reads every row's node whenever it
     * is laid out, and the action's options are not needed for this. */
    if (row->item || !row->choice) return;
    current = action_current(row->choice);
    if (current == ACTION_VALUE_NONE) {
        /* The setting holds an option a mod added to the row's table (HIGH
         * ISO NR's LUMA NR OFF), which stock's own choice does not list:
         * the row's action knows it. */
        struct FM_Action held;
        if (action == FM_ACTION_NONE || FM_Action_get(action, &held) != FM_Result_DONE ||
            held.current == FM_ACTION_NONE) return;
        current = held.current;
    }
    resource = x70_menu_row_value_resource(row, current);
    if (!resource && FM_StockMenu_pictured(row->child, current)) {
        /* Stock draws the option itself (MIC LEVEL ADJUSTMENT's level
         * meter): the setting's action names it, as the row's popup does. */
        action_caption(row->choice, current, out->utf8, sizeof out->utf8);
        if (out->utf8[0]) return;
    }
    /* Stock draws nothing beside a row that has no compact form. */
    out->resource = resource ? resource : FM_TEXT_EMPTY;
    if (resource) FM_StockMenu_copyText(out, FM_StockMenu_caption(resource, 0));
}

/* What a declaration that only shows a value shows: the setting's current
 * value resource, or, for a hand-written row that draws its own value, the
 * resource it names (AE/AF & SCENE's short forms). */
static void FM_StockMenu_valueText(const struct x70_menu_row *row, struct FM_Text *out)
{
    const struct x70_menu_item *item = row->item;
    unsigned int resource;
    if (!item) return;
    resource = x70_menu_item_value_resource(item);
    /* A hand-written row's own value is a lib/resources text: any other
     * resource it names is artwork, which stock's caption lookup would read
     * as a stock text id. */
    if (!resource && item->value_resource && x70_text_id(item->value_resource))
        resource = item->value_resource;
    out->resource = resource;
    FM_StockMenu_copyText(out, resource ? FM_StockMenu_caption(resource, 0) :
             item->value_text ? item->value_text(item) : item->value_label);
}

static int FM_StockMenu_presenting(FM_MenuId id);

static void FM_StockMenu_describe(FM_MenuId id, FM_ActionId action,
                     const struct x70_menu_row *row, int shown, struct FM_MenuNode *out)
{
    out->id = id;
    /* A row written into stock's table for a node of the menu tree is not
     * one of stock's: the tree lists the node itself. */
    if (row->item && row->item->tree_node) shown = 0;
    if (!shown) {
        /* A hidden row keeps its place and its id; lib/menu/rows gives it
         * no label until it is shown. */
        out->kind = !FM_Id_item(id) && action != FM_ACTION_NONE ? FM_MenuKind_VALUE :
            !FM_Id_item(id) ? FM_MenuKind_PAGE : FM_MenuKind_INFO;
        out->action = action;
        out->status = FM_MenuStatus_HIDDEN;
        if (!FM_Id_item(id) && out->kind == FM_MenuKind_PAGE)
            out->child_count = FM_StockMenu_rowTotal(row->node);
        return;
    }
    out->status = row->status == 2 || (row->flags & X70_MENU_ROW_HELD) ?
        FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
    /* The provider resolves its own text ids: a consumer reads the text. */
    if (row->label_text) FM_StockMenu_copyText(&out->label, row->label_text);
    else FM_StockMenu_stockLabel(row->label, out);
    if (row->icon) {
        out->icon.kind = row->icon >= 0xf000u && row->icon <= 0xfaffu ?
            FM_IconKind_GLYPH : FM_IconKind_ARTWORK;
        out->icon.value = row->icon;
    }
    /* A check box whose row was entered to present the page it opens is
     * the link to that page until it is left. */
    if ((row->flags & X70_MENU_ROW_CHECKBOX) && !FM_StockMenu_presenting(id)) {
        out->kind = FM_MenuKind_VALUE;
        out->action = action;
        FM_StockMenu_views(row, out);
        return;
    }
    switch (row->kind) {
    case X70_MENU_ROW_CHOICE:
        out->kind = FM_MenuKind_VALUE;
        out->action = action;
        FM_StockMenu_nodeValue(row, action, &out->value);
        break;
    case X70_MENU_ROW_HEADING:
        out->kind = FM_MenuKind_INFO;
        break;
    case X70_MENU_ROW_VALUE:
        out->kind = FM_MenuKind_INFO;
        FM_StockMenu_valueText(row, &out->value);
        break;
    case X70_MENU_ROW_BACK:
        out->kind = FM_MenuKind_LINK;
        out->target = FM_StockMenu_pageId(row->parent->parent_14);
        break;
    default:
        if (!FM_StockMenu_opensPage(row, shown)) {
            struct FM_Action described;
            const int answered = FM_Action_get(action, &described) == FM_Result_DONE;
            if (!answered && row->kind == X70_MENU_ROW_NATIVE) {
                /* A screen stock draws itself: a page that lists nothing.
                 * The body names the view that shows it. */
                out->kind = FM_MenuKind_PAGE;
                break;
            }
            /* A declaration's command, unless its action says it is a
             * value (a level the body steps). */
            out->action = action;
            out->kind = answered && described.kind != FM_ActionKind_COMMAND ?
                FM_MenuKind_VALUE : FM_MenuKind_COMMAND;
        } else if (FM_Id_item(id)) {
            out->kind = FM_MenuKind_LINK;
            out->target = FM_StockMenu_pageId(row->node);
            /* The page may have no row of its own to name it. */
            linked.page = row->node;
            linked.label = out->label;
            linked.icon = out->icon;
        } else {
            out->kind = FM_MenuKind_PAGE;
            out->child_count = FM_StockMenu_rowTotal(row->node);
        }
        break;
    }
    /* A hand-written row shows its own live value beside its label, as
     * stock's row painter takes it from value_text or the value resource it
     * names: TONE CURVE's H0 S0, AE/AF-LOCK MODE's AE-L. */
    if (row->item && !row->item->tree_node &&
        (row->item->value_text || row->item->value_label || row->item->value_resource))
        FM_StockMenu_valueText(row, &out->value);
    FM_StockMenu_views(row, out);
}

static void FM_StockMenu_describeTop(const struct x70_menu_node *node, struct FM_MenuNode *out)
{
    struct x70_menu_tab tabs[X70_MENU_TAB_LIMIT];
    int at, index, count;
    for (at = 0; at < TOPS && FM_StockMenu_anchor(tops[at]) != node; ++at) {}
    if (at == TOPS) return;
    if (!topLooks[at].read) {
        topLooks[at].read = 1;
        count = x70_menu_root_tabs(node, tabs, X70_MENU_TAB_LIMIT);
        for (index = 0; index < count; ++index) {
            if (tabs[index].foreign || tabs[index].root != node) continue;
            topLooks[at].title = tabs[index].title;
            topLooks[at].artwork = tabs[index].tab_vector;
            break;
        }
    }
    out->label.resource = topLooks[at].title;
    if (topLooks[at].title)
        FM_StockMenu_copyText(&out->label, FM_StockMenu_caption(topLooks[at].title, 0));
    if (topLooks[at].artwork) {
        out->icon.kind = FM_IconKind_ARTWORK;
        out->icon.value = topLooks[at].artwork;
    }
}

enum FM_Result FM_MenuBody_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    const struct x70_menu_node *node = FM_StockMenu_pageAt(id), *parent;
    struct x70_menu_row row;
    int raw, shown;
    unsigned int key_raw;
    if (!out) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->id = id;
    out->action = FM_ACTION_NONE;
    out->target = FM_MENU_NONE;
    if (id == ROOT) {
        out->kind = FM_MenuKind_PAGE;
        out->child_count = FM_StockMenu_topCount();
        return FM_Result_DONE;
    }
    if (!node) {
        FM_ActionId action;
        if (!FM_StockMenu_keyRow(id, &parent, &key_raw)) return FM_Result_REJECTED;
        shown = FM_StockMenu_rawRow(parent, key_raw, &row);
        if (shown < 0) return FM_Result_REJECTED;
        action = FM_Id_make(FM_Id_number(FM_StockMenu_pageId(parent)), (uint16_t)(key_raw + 1));
        FM_StockMenu_describe(id, action, &row, shown, out);
        return FM_Result_DONE;
    }
    if (FM_Id_item(id)) {
        raw = (int)FM_Id_item(id) - 1;
        shown = FM_StockMenu_rawRow(node, (unsigned int)raw, &row);
        /* A row that owns its page is named by the page's id; a row the
         * build wrote for a tree node keeps its place, hidden. */
        if (shown < 0 || (!(row.item && row.item->tree_node) &&
                          FM_StockMenu_opensPage(&row, shown) && FM_StockMenu_owns(&row)))
            return FM_Result_REJECTED;
        FM_StockMenu_describe(id, id, &row, shown, out);
        return FM_Result_DONE;
    }
    parent = node->parent_14;
    raw = FM_StockMenu_isTop(node) ? -1 : FM_StockMenu_rowOpening(parent, node);
    if (raw >= 0) {
        const struct x70_menu_item *opener = x70_menu_row_item(parent, (unsigned int)raw);
        /* A page the build wrote for a node of the menu tree is described by
         * that node; only its rows are read here. Reading its row would run
         * the record's own functions, which ask the tree, which asks for
         * this page again. */
        if (opener && opener->tree_node) {
            out->kind = FM_MenuKind_PAGE;
            out->child_count = FM_StockMenu_rowTotal(node);
            return FM_Result_DONE;
        }
        shown = FM_StockMenu_rawRow(parent, (unsigned int)raw, &row);
        if (shown >= 0 && FM_StockMenu_owns(&row)) {
            const FM_MenuId page = FM_StockMenu_pageId(parent);
            const FM_ActionId action = FM_StockMenu_opensPage(&row, shown) ? FM_ACTION_NONE :
                FM_Id_make(FM_Id_number(page), (uint16_t)(raw + 1));
            FM_StockMenu_describe(id, action, &row, shown, out);
            return FM_Result_DONE;
        }
    }
    /* A top-level menu, or a page only links reach: a mod page several
     * rows open. Stock's tables give such a page no name, so it has the
     * name of the link that was read to reach it. */
    out->kind = FM_MenuKind_PAGE;
    out->child_count = FM_StockMenu_rowTotal(node);
    FM_StockMenu_describeTop(node, out);
    if (FM_StockMenu_topIsHidden(node)) out->status = FM_MenuStatus_HIDDEN;
    if (!out->label.utf8[0] && linked.page == node) {
        out->label = linked.label;
        out->icon = linked.icon;
    }
    return FM_Result_DONE;
}

FM_MenuId FM_MenuBody_getChildId(FM_MenuId parent, int index)
{
    const struct x70_menu_node *node = FM_StockMenu_pageAt(parent);
    struct x70_menu_row row;
    FM_MenuId anchor;
    int shown;
    if (index < 0) return FM_MENU_NONE;
    if (parent == ROOT) return FM_StockMenu_pageId(FM_StockMenu_top(index));
    if (FM_Id_item(parent) || !FM_StockMenu_hasRow(node, index)) return FM_MENU_NONE;
    shown = FM_StockMenu_rawRow(node, (unsigned int)index, &row);
    /* A row the projection wrote for a tree node is that node, and a
     * computed row is the list's child at its place: the tree lists a menu
     * where the page that holds its record has it, so the page reads in one
     * order whichever interface shows it. A computed row past its list's end
     * on one of stock's own pages keeps its place, hidden. A hand-written
     * row keeps its own id. */
    if (shown >= 0 && row.item && row.item->tree_node) {
        const FM_MenuId listed = FM_Projection_rowNode(row.item);
        /* A group with a label is one child, its heading and rows together:
         * the heading's record is the group, and its rows' are read past. */
        if (listed != FM_MENU_NONE && FM_Projection_listedByGroup(row.item)) return FM_MENU_NONE;
        if (listed != FM_MENU_NONE || row.item->parent_item) return listed;
    }
    if (shown >= 0 && FM_StockMenu_owns(&row)) {
        /* An anchored row carries the anchor's id; a page row carries its
         * page's, and every other row its page/raw id. */
        anchor = FM_StockMenu_anchorId(row.node);
        if (anchor != FM_MENU_NONE) return anchor;
        /* A declared page's record is not its page here: the row keeps
         * its place, and the tree lists the page where it is attached. */
        if (!(row.item && row.item->tree_node) && FM_StockMenu_opensPage(&row, shown))
            return FM_StockMenu_pageId(row.node);
    }
    if (shown >= 0 && !node->children_18[index].node) {
        anchor = FM_StockMenu_keyAnchor(node, row.key);
        if (anchor != FM_MENU_NONE) return anchor;
    }
    return FM_Id_make(FM_Id_number(parent), (uint16_t)(index + 1));
}

FM_MenuId FM_MenuBody_getParentId(FM_MenuId id)
{
    const struct x70_menu_node *node = FM_StockMenu_pageAt(id);
    const struct x70_menu_node *parent;
    struct x70_menu_row row;
    int raw, shown;
    unsigned int key_raw;
    if (!node) return FM_StockMenu_keyRow(id, &parent, &key_raw) ?
        FM_StockMenu_pageId(parent) : FM_MENU_NONE;
    if (FM_Id_item(id))
        return (int)FM_Id_item(id) <= FM_StockMenu_rowTotal(node) ?
            FM_Id_make(FM_Id_number(id), 0) : FM_MENU_NONE;
    if (FM_StockMenu_isTop(node)) return ROOT;
    raw = FM_StockMenu_rowOpening(node->parent_14, node);
    if (raw < 0) return FM_MENU_NONE;
    shown = FM_StockMenu_rawRow(node->parent_14, (unsigned int)raw, &row);
    return shown >= 0 && FM_StockMenu_owns(&row) ?
        FM_StockMenu_pageId(node->parent_14) : FM_MENU_NONE;
}

FM_MenuId FM_MenuBody_getRootId(void)
{
    return ROOT;
}

/* A mod page declared through lib/menu has rows only while it is presented:
 * entering the row that opens it presents it, and leaving that row ends it. */
static int FM_StockMenu_describedRow(FM_MenuId id, struct x70_menu_row *row)
{
    const struct x70_menu_node *parent;
    unsigned int raw;
    return FM_StockMenu_nativeRow(id, &parent, &raw) && FM_StockMenu_rawRow(parent, raw, row) > 0;
}

__attribute__((weak))
void FM_StockMenu_opened(const struct x70_menu_row *row)
{
    (void)row;
}

/* The pages presented, by the row that was entered: the row can be hidden
 * by the time it is left. */
static struct {
    FM_MenuId id;
    const struct x70_menu_item *page;
} presented[PRESENTED_LIMIT];

static int FM_StockMenu_presenting(FM_MenuId id)
{
    int index;
    for (index = 0; index < PRESENTED_LIMIT; ++index)
        if (presented[index].page && presented[index].id == id) return 1;
    return 0;
}

void FM_MenuBody_enter(FM_MenuId id)
{
    struct x70_menu_row row;
    const struct x70_menu_item *page;
    int index;
    if (id == ROOT) {
        /* The menu opens: read the top-level menus' titles, and which places
         * name no node, again. */
        memset(topLooks, 0, sizeof topLooks);
        memset(nodeless, 0, sizeof nodeless);
        menuOpen = 1;
        return;
    }
    if (!FM_StockMenu_describedRow(id, &row)) return;
    if (row.child) FM_StockMenu_opened(&row);
    if (!(row.flags & X70_MENU_ROW_DECLARED_PAGE)) return;
    page = row.item;
    for (index = 0; index < PRESENTED_LIMIT && presented[index].page; ++index) {}
    if (index == PRESENTED_LIMIT || x70_menu_page_present(page)) return;
    presented[index].id = id;
    presented[index].page = page;
}

void FM_MenuBody_leave(FM_MenuId id)
{
    int index;
    if (id == ROOT) {
        menuOpen = 0;
        return;
    }
    for (index = PRESENTED_LIMIT - 1; index >= 0; --index)
        if (presented[index].page && presented[index].id == id) {
            (void)x70_menu_page_present_end(presented[index].page);
            presented[index].page = 0;
            return;
        }
}

FM_MenuId FM_StockMenu_id(const struct x70_menu_node *node)
{
    return FM_StockMenu_pageId(node);
}

const struct x70_menu_node *FM_StockMenu_node(FM_MenuId page)
{
    return FM_Id_item(page) ? 0 : FM_StockMenu_pageAt(page);
}

FM_MenuId FM_StockMenu_rowId(const struct x70_menu_node *parent, unsigned int raw)
{
    return FM_MenuBody_getChildId(FM_StockMenu_pageId(parent), (int)raw);
}

int FM_StockMenu_nativeRow(FM_MenuId id, const struct x70_menu_node **parent, unsigned int *raw)
{
    const struct x70_menu_node *node = FM_StockMenu_pageAt(id);
    struct x70_menu_row row;
    int index, shown;
    if (!node) return FM_StockMenu_keyRow(id, parent, raw);
    if (FM_Id_item(id)) {
        if ((int)FM_Id_item(id) > FM_StockMenu_rowTotal(node)) return 0;
        *parent = node;
        *raw = (unsigned int)FM_Id_item(id) - 1;
        return 1;
    }
    /* A page's or value row's anchor id names the row that owns it. */
    index = FM_StockMenu_isTop(node) ? -1 : FM_StockMenu_rowOpening(node->parent_14, node);
    if (index < 0) return 0;
    shown = FM_StockMenu_rawRow(node->parent_14, (unsigned int)index, &row);
    if (shown < 0 || !FM_StockMenu_owns(&row)) return 0;
    *parent = node->parent_14;
    *raw = (unsigned int)index;
    return 1;
}

void FM_StockMenu_boot(void)
{
    FM_Projection_stockPage = FM_StockMenu_id;
    FM_MenuBody_publish();
}
