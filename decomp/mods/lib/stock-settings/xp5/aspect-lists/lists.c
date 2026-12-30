/* Extend XP5's stock ASPECT RATIO and IMAGE SIZE lists with 65:24 and 7:6. */
#include <stdbool.h>
#include <stdint.h>

#include "api.h"
#include "visibility.h"
#include "fm_xp5_aspect_lists.h"
#include "stock_settings_xp5_aspect_lists_target.generated.h"
#include "fm_menu_stock.h"
#include "fm_menu_xp5.h"

#define LIST_FIELD(field) STOCK_SETTINGS_XP5_ASPECT_LISTS_##field
#define STOCK_NODE(field) ((struct fm_menu_node *)(uintptr_t)LIST_FIELD(field))

enum {
    LABEL_TEXT = 0x10 / sizeof(uint32_t),
    FN_ROWS = LIST_FIELD(ASPECT_FN_NODE_ROWS), FN_ADDED = 2,
    SIZE_ROWS = 20, SIZE_ADDED = 6,
};

/* A row inserted after the stock row `after`, and the caption of its label. */
struct insertion {
    int after, key;
    const uint16_t *caption;
};

/* Catalog rows no screen refers to, one run per picture size (found by scanning
 * the images). Each added row shows
 * the one at the same place in its list's run. */
static const unsigned int fn_pictures[] = {0xff0004f9u, 0xff0004fau}; /* 36 x 36 */
static const unsigned int value_pictures[] = {/* 150 x 42 */
    0xff00006bu, 0xff00006cu, 0xff00006du, 0xff00006eu, 0xff00006fu, 0xff000070u};
static const unsigned int popup_pictures[] = {/* 72 x 36 */
    0xff000fa7u, 0xff000fa8u, 0xff000fa9u, 0xff000faau, 0xff000fabu, 0xff000facu};
static const unsigned int tile_pictures[] = {/* 80 x 48 */
    0xff001014u, 0xff001015u, 0xff001016u, 0xff001017u, 0xff001018u, 0xff001019u};

struct list {
    struct fm_menu_node *stock;
    int index, setting;
    unsigned int artwork; /* word of a record that holds its artwork id */
    unsigned int rows;
    const unsigned int *pictures; /* catalog ids for the pictures of the added rows */
    enum FM_Xp5AspectListSurface surface; /* whose pictures the added rows show */
    const struct insertion *insertions;
    unsigned int added;
    /* A picker opened from a page row: that page, the row's key, and the page's copy. */
    const struct fm_menu_node *parent;
    int parent_key;
    struct fm_menu_node *parent_copy;
    struct fm_menu_row *parent_rows;
    struct fm_menu_node *node;
    /* For a list stock copies into RAM each time it opens (the Q menu's tile):
     * the answer for that copy, which keeps the copy's own parent and ordinal. */
    struct fm_menu_node *instance;
    struct fm_menu_row *copy_rows;
    unsigned char *copy_records;
    unsigned int ready, building;
};

static const uint16_t c65_24[] = u"65:24", c7_6[] = u"7:6";
/* IMAGE SIZE's choices are a size badge glyph (L U+F056, M U+F057, S U+F058; read
 * off the emulator's list), two spaces and a ratio glyph of stock's icon font:
 * 5:4 is U+F32E, and the font also has 7:6 at U+F32F and 65:24 at U+F330. */
static const uint16_t cl65[] = u"\uF056  \uF330", cl7[] = u"\uF056  \uF32F";
static const uint16_t cm65[] = u"\uF057  \uF330", cm7[] = u"\uF057  \uF32F";
static const uint16_t cs65[] = u"\uF058  \uF330", cs7[] = u"\uF058  \uF32F";

/* Stock row keys: the function list 3:2, 16:9, 1:1, 4:3, 5:4 take 0x24..0x28
 * of the aspect table; the IMAGE SIZE list orders its rows by size. A key is
 * 9 * size (L 0, M 1, S 2) plus the aspect code. */
static const struct insertion fn_added[FN_ADDED] = {
    {0x28, 39, c65_24}, {0x28, 41, c7_6},
};
static const struct insertion size_added[SIZE_ADDED] = {
    {5, 4, cl65}, {5, 6, cl7}, {14, 13, cm65}, {14, 15, cm7}, {23, 22, cs65}, {23, 24, cs7},
};
static struct {
    struct fm_menu_node node;
    struct fm_menu_row rows[FN_ROWS + FN_ADDED + 1];
    _Alignas(16) unsigned char records[(FN_ROWS + FN_ADDED + 1) * FM_MENU_RECORD_BYTES];
} fn_copy;
enum { SIZE_PARENT_ROWS = LIST_FIELD(IMAGE_SIZE_PARENT_NODE_ROWS) };
static struct fm_menu_node size_parent_copy;
static struct fm_menu_row size_parent_rows[SIZE_PARENT_ROWS + 1];
struct size_storage {
    struct fm_menu_node node;
    struct fm_menu_row rows[SIZE_ROWS + SIZE_ADDED + 1];
    _Alignas(16) unsigned char records[(SIZE_ROWS + SIZE_ADDED + 1) * FM_MENU_RECORD_BYTES];
};
static struct size_storage size_copy, popup_copy, tile_copy;
static struct fm_menu_node tile_instance;

static struct list lists[] = {
    {.stock = STOCK_NODE(ASPECT_FN_NODE), .index = LIST_FIELD(ASPECT_FN_NODE_INDEX),
     .setting = LIST_FIELD(ASPECT_FN_NODE_SETTING), .artwork = LIST_FIELD(ASPECT_FN_NODE_ARTWORK_WORD),
     .rows = LIST_FIELD(ASPECT_FN_NODE_ROWS), .pictures = fn_pictures, .surface = FM_XP5_ASPECT_LIST_FN, .insertions = fn_added, .added = FN_ADDED, .node = &fn_copy.node,
     .copy_rows = fn_copy.rows, .copy_records = fn_copy.records},
    {.stock = STOCK_NODE(IMAGE_SIZE_VALUE_NODE), .index = LIST_FIELD(IMAGE_SIZE_VALUE_NODE_INDEX),
     .setting = LIST_FIELD(IMAGE_SIZE_VALUE_NODE_SETTING), .artwork = LIST_FIELD(IMAGE_SIZE_VALUE_NODE_ARTWORK_WORD),
     .rows = LIST_FIELD(IMAGE_SIZE_VALUE_NODE_ROWS), .pictures = value_pictures, .surface = FM_XP5_ASPECT_LIST_VALUE, .insertions = size_added, .added = SIZE_ADDED,
     .parent = STOCK_NODE(IMAGE_SIZE_PARENT_NODE), .parent_key = LIST_FIELD(IMAGE_SIZE_PARENT_NODE_KEY),
     .parent_copy = &size_parent_copy, .parent_rows = size_parent_rows, .node = &size_copy.node,
     .copy_rows = size_copy.rows, .copy_records = size_copy.records},
    /* The popup Fn and Q open: its records name their picture in the label word. */
    {.stock = STOCK_NODE(IMAGE_SIZE_POPUP_NODE), .index = LIST_FIELD(IMAGE_SIZE_POPUP_NODE_INDEX),
     .setting = LIST_FIELD(IMAGE_SIZE_POPUP_NODE_SETTING), .artwork = LIST_FIELD(IMAGE_SIZE_POPUP_NODE_ARTWORK_WORD),
     .rows = LIST_FIELD(IMAGE_SIZE_POPUP_NODE_ROWS), .pictures = popup_pictures, .surface = FM_XP5_ASPECT_LIST_POPUP, .insertions = size_added, .added = SIZE_ADDED, .node = &popup_copy.node,
     .copy_rows = popup_copy.rows, .copy_records = popup_copy.records},
    /* The Q menu's IMAGE SIZE tile: stock copies this template into the tile's child. */
    {.stock = STOCK_NODE(IMAGE_SIZE_TILE_NODE), .index = LIST_FIELD(IMAGE_SIZE_TILE_NODE_INDEX),
     .setting = LIST_FIELD(IMAGE_SIZE_TILE_NODE_SETTING), .artwork = LIST_FIELD(IMAGE_SIZE_TILE_NODE_ARTWORK_WORD),
     .rows = LIST_FIELD(IMAGE_SIZE_TILE_NODE_ROWS), .pictures = tile_pictures, .surface = FM_XP5_ASPECT_LIST_TILE, .insertions = size_added, .added = SIZE_ADDED, .node = &tile_copy.node, .instance = &tile_instance,
     .copy_rows = tile_copy.rows, .copy_records = tile_copy.records},
};

_Static_assert(LIST_FIELD(IMAGE_SIZE_VALUE_NODE_ROWS) <= SIZE_ROWS &&
               LIST_FIELD(IMAGE_SIZE_POPUP_NODE_ROWS) <= SIZE_ROWS &&
               LIST_FIELD(IMAGE_SIZE_TILE_NODE_ROWS) <= SIZE_ROWS, "IMAGE SIZE shadow capacity");
_Static_assert(LIST_FIELD(ASPECT_FN_NODE_ARTWORK_WORD) < FM_MENU_RECORD_BYTES / sizeof(uint32_t) &&
               LIST_FIELD(IMAGE_SIZE_VALUE_NODE_ARTWORK_WORD) < FM_MENU_RECORD_BYTES / sizeof(uint32_t) &&
               LIST_FIELD(IMAGE_SIZE_POPUP_NODE_ARTWORK_WORD) < FM_MENU_RECORD_BYTES / sizeof(uint32_t) &&
               LIST_FIELD(IMAGE_SIZE_TILE_NODE_ARTWORK_WORD) < FM_MENU_RECORD_BYTES / sizeof(uint32_t),
               "Artwork word fits a menu record");
_Static_assert(LIST_FIELD(IMAGE_SIZE_POPUP_NODE_SETTING) == LIST_FIELD(IMAGE_SIZE_VALUE_NODE_SETTING) &&
               LIST_FIELD(IMAGE_SIZE_TILE_NODE_SETTING) == LIST_FIELD(IMAGE_SIZE_VALUE_NODE_SETTING),
               "IMAGE SIZE surfaces share a stock setting");

static bool (*visibility)(void);
static FM_Xp5AspectListArtwork replace_artwork;

bool FM_Xp5AspectLists_visible(void)
{
    bool (*visible)(void) = __atomic_load_n(&visibility, __ATOMIC_ACQUIRE);
    return visible && visible();
}

bool FM_Xp5AspectLists_isSizeChooser(const struct fm_menu_node *node)
{
    return node && node->setting == LIST_FIELD(IMAGE_SIZE_VALUE_NODE_SETTING) &&
           (node->index == LIST_FIELD(IMAGE_SIZE_VALUE_NODE_INDEX) ||
            node->index == LIST_FIELD(IMAGE_SIZE_POPUP_NODE_INDEX));
}

bool FM_Xp5AspectLists_inSizeChooser(void)
{
    return FM_Xp5AspectLists_isSizeChooser(menu_cursor);
}

static bool build(struct list *list)
{
    const struct fm_menu_node *stock = list->stock;
    if (stock->index != list->index || stock->setting != list->setting || !stock->records ||
        fm_menu_row_count(stock) != (int)list->rows)
        return false;
    const uint16_t *captions[SIZE_ADDED];
    for (unsigned int i = 0; i < list->added; ++i)
        captions[i] = list->insertions[i].caption;
    unsigned int text = FM_MenuStock_publishCaptions(captions, list->added);
    if (!text)
        return false;
    unsigned int out = 0;
    for (unsigned int i = 0; i < list->rows; ++i) {
        const unsigned char *record = stock->records + (size_t)i * FM_MENU_RECORD_BYTES;
        fm_menu_copy_bytes(list->copy_rows + out, stock->children + i, sizeof *list->copy_rows);
        fm_menu_copy_bytes(list->copy_records + (size_t)out * FM_MENU_RECORD_BYTES, record,
                           FM_MENU_RECORD_BYTES);
        ++out;
        for (unsigned int j = 0; j < list->added; ++j) {
            if (list->insertions[j].after != stock->children[i].key)
                continue;
            struct fm_menu_row *row = list->copy_rows + out;
            fm_menu_copy_bytes(row, stock->children + i, sizeof *row);
            row->key = list->insertions[j].key;
            unsigned char *copy = list->copy_records + (size_t)out * FM_MENU_RECORD_BYTES;
            fm_menu_copy_bytes(copy, record, FM_MENU_RECORD_BYTES);
            unsigned int id = list->pictures[j];
            uint32_t shown = replace_artwork(list->surface, j, id) ? id : 0;
            ((uint32_t *)copy)[list->artwork] = shown;
            ((uint32_t *)copy)[LABEL_TEXT] = text + j;
            ++out;
        }
    }
    fm_menu_copy_bytes(list->copy_rows + out, stock->children + list->rows, sizeof *list->copy_rows);
    fm_menu_copy_bytes(list->copy_records + (size_t)out * FM_MENU_RECORD_BYTES,
                       stock->records + (size_t)list->rows * FM_MENU_RECORD_BYTES, FM_MENU_RECORD_BYTES);
    *list->node = *stock;
    list->node->children = list->copy_rows;
    list->node->records = list->copy_records;
    if (list->parent) {
        const struct fm_menu_node *parent = list->parent;
        int row = fm_menu_row_index(parent, list->parent_key);
        if (row < 0 || parent->children[row].child != stock || fm_menu_row_count(parent) != SIZE_PARENT_ROWS)
            return false;
        *list->parent_copy = *parent;
        fm_menu_copy_bytes(list->parent_rows, parent->children, (SIZE_PARENT_ROWS + 1) * sizeof *list->parent_rows);
        list->parent_rows[row].child = list->node;
        list->parent_copy->children = list->parent_rows;
    }
    return true;
}

/* The cursor and the renderer reach the same copy: build it once, retry on a
 * later lookup while the text overlay still loads. */
static bool prepare(struct list *list)
{
    if (__atomic_load_n(&list->ready, __ATOMIC_ACQUIRE))
        return true;
    if (__atomic_exchange_n(&list->building, 1u, __ATOMIC_ACQUIRE))
        return false;
    bool built = __atomic_load_n(&list->ready, __ATOMIC_RELAXED) || build(list);
    if (built)
        __atomic_store_n(&list->ready, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&list->building, 0u, __ATOMIC_RELEASE);
    return built;
}

/* Stock reads a tile's records (picture and text by key) through the Q menu's
 * grid page, whose row holds the tile's RAM copy: the page is answered with a
 * copy whose row for IMAGE SIZE holds the extended tile. */
enum { GRID_ROWS = 16 };
static struct fm_menu_node grid_copy;
static struct fm_menu_row grid_rows[GRID_ROWS + 1];

static struct fm_menu_node *shadow_grid(struct fm_menu_node *grid)
{
    int count = grid->children ? fm_menu_row_count(grid) : -1;
    if (count <= 0 || count > GRID_ROWS)
        return grid;
    for (unsigned int i = 0; i < sizeof lists / sizeof *lists; ++i) {
        struct list *list = &lists[i];
        if (!list->instance)
            continue;
        for (int row = 0; row < count; ++row) {
            struct fm_menu_node *child = grid->children[row].child;
            if (!child || child->index != list->stock->index || child->setting != list->stock->setting ||
                child->children != list->stock->children || child->records != list->stock->records ||
                !prepare(list))
                continue;
            *list->instance = *child;
            list->instance->children = list->node->children;
            list->instance->records = list->node->records;
            grid_copy = *grid;
            fm_menu_copy_bytes(grid_rows, grid->children, (size_t)(count + 1) * sizeof *grid_rows);
            grid_rows[row].child = list->instance;
            grid_copy.children = grid_rows;
            return &grid_copy;
        }
    }
    return grid;
}

static struct fm_menu_node *shadow(struct fm_menu_node *node)
{
    if (!node || !FM_Xp5AspectLists_visible())
        return node;
    for (unsigned int i = 0; i < sizeof lists / sizeof *lists; ++i) {
        struct list *list = &lists[i];
        if (node == list->stock)
            return prepare(list) ? list->node : node;
        if (list->instance && node->index == list->stock->index && node->setting == list->stock->setting &&
            node->children == list->stock->children && node->records == list->stock->records && prepare(list)) {
            *list->instance = *node;
            list->instance->children = list->node->children;
            list->instance->records = list->node->records;
            return list->instance;
        }
    }
    return shadow_grid(node);
}

static struct fm_menu_node *map(struct fm_menu_node *node, const struct fm_menu_node *active)
{
    (void)active;
    return shadow(node);
}

/* The page a picker's row opens it from, as stock has it. */
static bool parent_matches(const struct list *list, const struct fm_menu_node *node)
{
    const struct fm_menu_node *stock = list->parent;
    if (!node || node->index != stock->index || node->ordinal != stock->ordinal ||
        node->parent != stock->parent || node->setting != stock->setting)
        return false;
    int row = fm_menu_row_index(node, list->parent_key);
    return row >= 0 && node->children[row].child == list->stock;
}

static struct fm_menu_node *enter(struct fm_menu_node *node, const struct fm_menu_node *active,
                                  const struct fm_menu_row *siblings)
{
    for (unsigned int i = 0; i < sizeof lists / sizeof *lists; ++i) {
        struct list *list = &lists[i];
        if (list->parent && node == list->stock && FM_Xp5AspectLists_visible() &&
            parent_matches(list, active) && siblings == active->children && prepare(list))
            return list->node;
    }
    return node;
}

static struct fm_menu_node *draw_parent(struct list *list, struct fm_menu_node *registered,
                                        const struct fm_menu_node *active)
{
    if (!FM_Xp5AspectLists_visible() || registered != list->parent)
        return registered;
    if (active == list->node)
        return list->parent_copy;
    if (active == registered && prepare(list))
        return list->parent_copy;
    return registered;
}

static struct fm_menu_node *draw(int index, struct fm_menu_node *registered,
                                 const struct fm_menu_node *active)
{
    for (unsigned int i = 0; i < sizeof lists / sizeof *lists; ++i)
        if (lists[i].parent && index == lists[i].parent->index)
            return draw_parent(&lists[i], registered, active);
    return registered;
}

static const struct fm_menu_node *list_info(int index, int setting)
{
    for (unsigned int i = 0; i < sizeof lists / sizeof *lists; ++i) {
        struct list *list = &lists[i];
        if (!list->parent || index != list->parent->index || setting != list->setting ||
            !parent_matches(list, menu_cursor))
            continue;
        struct fm_menu_node *parent = (struct fm_menu_node *)list->parent;
        return draw_parent(list, parent, parent);
    }
    return NULL;
}

static const struct FM_MenuStockExtension extension = {
    .map = map, .cursor = shadow, .enter = enter, .draw = draw, .list_info = list_info,
};

bool FM_Xp5AspectLists_install(bool (*visible)(void), FM_Xp5AspectListArtwork artwork)
{
    if (!visible || !artwork)
        return false;
    bool (*installed)(void) = __atomic_load_n(&visibility, __ATOMIC_ACQUIRE);
    if (installed)
        return installed == visible && replace_artwork == artwork;
    if (!FM_MenuStock_extend(&extension))
        return false;
    replace_artwork = artwork;
    __atomic_store_n(&visibility, visible, __ATOMIC_RELEASE);
    return true;
}
