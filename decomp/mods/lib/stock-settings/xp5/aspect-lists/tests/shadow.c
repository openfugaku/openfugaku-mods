#include <assert.h>
#include <string.h>

#include "api.h"
#include "fm_stock_row_status.h"
#include "fm_xp5_aspect_lists.h"
#include "navigation.h"
#include "position.h"

FM_EVENT_DEFINE(FM_StockRowStatus);

struct fm_menu_node *FM_MenuStock_mapCursor(struct fm_menu_node *node);
struct fm_menu_node *FM_MenuStock_enterPicker(struct fm_menu_node *node, const struct fm_menu_row *siblings);

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

struct fm_menu_node fixture_fn, fixture_value, fixture_parent, fixture_popup, fixture_tile;
struct fm_menu_node *volatile menu_cursor;

const struct menu_registry_row {
    int index;
    int reserved;
    struct fm_menu_node *node;
} menu_registry[] = {
    {17, 0, &fixture_fn}, {129, 0, &fixture_value}, {16, 0, &fixture_popup},
    {4, 0, &fixture_tile}, {42, 0, &fixture_parent}, {0},
};

int FM_MenuStock_configure(void)
{
    return 0;
}

int FM_MenuPosition_hold(void)
{
    return 1;
}

void menu_submit_action(int action, int reason)
{
    (void)action;
    (void)reason;
}

static bool enabled = true, text_ready;

static bool visible(void)
{
    return enabled;
}

unsigned int FM_MenuStock_publishCaptions(const uint16_t *const *text, size_t count)
{
    assert(text[0] && (count == 2 || count == 6));
    return text_ready ? 100 : 0;
}

static bool replace_artwork(enum FM_Xp5AspectListSurface surface, unsigned int row, unsigned int id)
{
    assert(id && row < (surface == FM_XP5_ASPECT_LIST_FN ? 2u : 6u));
    return true;
}

static void setup(struct fm_menu_node *node, struct fm_menu_row *rows, unsigned char *records,
                  int index, int setting, const int *keys, int count)
{
    *node = (struct fm_menu_node){.index = index, .setting = setting, .children = rows, .records = records};
    for (int i = 0; i < count; ++i) {
        rows[i].key = keys[i];
        memset(records + i * FM_MENU_RECORD_BYTES, keys[i], FM_MENU_RECORD_BYTES);
    }
    rows[count].key = FM_MENU_END_KEY;
    memset(records + count * FM_MENU_RECORD_BYTES, 255, FM_MENU_RECORD_BYTES);
}

static void check_keys(const struct fm_menu_node *node, const int *expected, int count)
{
    assert(fm_menu_row_count(node) == count);
    for (int i = 0; i < count; ++i)
        assert(node->children[i].key == expected[i]);
    assert(node->children[count].key == FM_MENU_END_KEY);
    assert(node->records[count * FM_MENU_RECORD_BYTES] == 255);
}

static unsigned int status(unsigned int setting, unsigned int key)
{
    unsigned int result = FM_STOCK_ROW_HIDDEN;
    FM_StockRowStatus_emit(&(struct FM_StockRowStatus){setting, key, &result});
    return result;
}

int main(void)
{
    const int fn_stock_keys[] = {36, 37, 38, 35, 40};
    const int fn_extended[] = {36, 37, 38, 35, 40, 39, 41};
    const int size_keys[] = {1, 2, 3, 0, 5, 10, 11, 12, 9, 14,
                             19, 20, 21, 18, 23, 27, 28, 29, 30, 31};
    const int size_extended[] = {1, 2, 3, 0, 5, 4, 6, 10, 11, 12, 9, 14, 13, 15,
                                 19, 20, 21, 18, 23, 22, 24, 27, 28, 29, 30, 31};
    struct fm_menu_row fn_rows[6] = {0}, value_rows[21] = {0}, popup_rows[21] = {0},
                       tile_rows[21] = {0}, parent_rows[28] = {0};
    unsigned char fn_records[6][FM_MENU_RECORD_BYTES], value_records[21][FM_MENU_RECORD_BYTES],
                  popup_records[21][FM_MENU_RECORD_BYTES], tile_records[21][FM_MENU_RECORD_BYTES],
                  parent_records[28][FM_MENU_RECORD_BYTES];
    int parent_keys[27];
    for (int i = 0; i < COUNT(parent_keys); ++i)
        parent_keys[i] = 100 + i;
    setup(&fixture_fn, fn_rows, fn_records[0], 17, 0x7a8, fn_stock_keys, COUNT(fn_stock_keys));
    setup(&fixture_value, value_rows, value_records[0], 129, 0x7a3, size_keys, COUNT(size_keys));
    setup(&fixture_popup, popup_rows, popup_records[0], 16, 0x7a3, size_keys, COUNT(size_keys));
    setup(&fixture_tile, tile_rows, tile_records[0], 4, 0x7a3, size_keys, COUNT(size_keys));
    setup(&fixture_parent, parent_rows, parent_records[0], 42, 7, parent_keys, COUNT(parent_keys));
    fixture_value.parent = &fixture_parent;
    parent_rows[8].child = &fixture_value;

    assert(FM_MenuStock_mapCursor(&fixture_fn) == &fixture_fn);
    assert(status(0x7a8, 39) == FM_STOCK_ROW_HIDDEN);
    assert(FM_Xp5AspectLists_install(visible, replace_artwork));
    assert(FM_MenuStock_mapCursor(&fixture_fn) == &fixture_fn);
    text_ready = true;
    check_keys(FM_MenuStock_mapCursor(&fixture_fn), fn_extended, COUNT(fn_extended));
    check_keys(FM_MenuStock_mapCursor(&fixture_popup), size_extended, COUNT(size_extended));

    menu_cursor = &fixture_parent;
    struct fm_menu_node *value = FM_MenuStock_enterPicker(&fixture_value, parent_rows);
    assert(value != &fixture_value && value->parent == &fixture_parent);
    check_keys(value, size_extended, COUNT(size_extended));
    const struct fm_menu_node *parent = FM_MenuStock_listInfoLookup(42, 0x7a3);
    assert(parent != &fixture_parent && parent->children[8].child == value);
    assert(parent->index == fixture_parent.index && parent->ordinal == fixture_parent.ordinal);
    assert(parent_rows[8].child == &fixture_value);
    menu_cursor = value;
    assert(FM_MenuStock_drawLookup(42) == parent);

    struct fm_menu_node grid = {.index = 44}, instance = fixture_tile;
    struct fm_menu_row grid_rows[] = {{31, 0, &instance}, {FM_MENU_END_KEY, 0, NULL}};
    instance.parent = &grid;
    instance.ordinal = 9;
    grid.children = grid_rows;
    struct fm_menu_node *tile = FM_MenuStock_mapCursor(&instance);
    assert(tile != &instance && tile->index == instance.index);
    assert(tile->parent == &grid && tile->ordinal == 9);
    check_keys(tile, size_extended, COUNT(size_extended));
    struct fm_menu_node *shadow_grid = FM_MenuStock_mapCursor(&grid);
    assert(shadow_grid != &grid && shadow_grid->children[0].child == tile);
    assert(grid_rows[0].child == &instance && instance.children == tile_rows);
    check_keys(&fixture_tile, size_keys, COUNT(size_keys));

    for (unsigned int key = 0; key < 32; ++key) {
        bool added = key < 27 && (key % 9 == 4 || key % 9 == 6);
        assert(status(0x7a3, key) == (added ? 0u : FM_STOCK_ROW_HIDDEN));
    }
    assert(status(0x7a8, 39) == 0 && status(0x7a8, 41) == 0);
    enabled = false;
    assert(FM_MenuStock_mapCursor(&instance) == &instance);
    assert(status(0x7a8, 39) == FM_STOCK_ROW_HIDDEN);
}
