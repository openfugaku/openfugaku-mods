#include <assert.h>
#include <string.h>

#include "fm_menu_shadow.h"

static void assert_row(const struct fm_menu_row *actual, const struct fm_menu_row *expected)
{
    assert(actual->key == expected->key);
    assert(actual->reserved == expected->reserved);
    assert(actual->child == expected->child);
}

int main(void)
{
    struct fm_menu_node stock_child = {0};
    struct fm_menu_node added_children[2] = {0};
    struct fm_menu_row stock_rows[] = {
        {.key = 10, .child = &stock_child},
        {.key = FM_MENU_END_KEY, .reserved = 7},
    };
    const struct fm_menu_row extra_rows[] = {
        {.key = 20, .child = &added_children[0]},
        {.key = 30, .child = &added_children[1]},
    };
    unsigned char stock_records[2][FM_MENU_RECORD_BYTES];
    unsigned char extra_records[2][FM_MENU_RECORD_BYTES];
    memset(stock_records[0], 0x11, FM_MENU_RECORD_BYTES);
    memset(stock_records[1], 0x22, FM_MENU_RECORD_BYTES);
    memset(extra_records[0], 0x33, FM_MENU_RECORD_BYTES);
    memset(extra_records[1], 0x44, FM_MENU_RECORD_BYTES);

    struct fm_menu_node page = {
        .children = stock_rows,
        .records = &stock_records[0][0],
    };
    _Alignas(16) unsigned char arena[1024];
    memset(arena, 0xa5, sizeof arena);
    struct fm_menu_shadow shadow = {.arena = arena, .capacity = sizeof arena};

    assert(fm_menu_shadow_append(&shadow, &page, extra_rows, extra_records, 2) == 0);
    struct fm_menu_node *copy = fm_menu_shadow_map(&shadow, &page);
    assert(copy != &page);
    assert(fm_menu_shadow_owns(&shadow, copy));
    assert(fm_menu_shadow_map(&shadow, &stock_child) == &stock_child);
    assert(fm_menu_row_count(copy) == 3);
    assert_row(&copy->children[0], &stock_rows[0]);
    assert_row(&copy->children[1], &extra_rows[0]);
    assert_row(&copy->children[2], &extra_rows[1]);
    assert_row(&copy->children[3], &stock_rows[1]);
    assert(memcmp(copy->records, stock_records[0], FM_MENU_RECORD_BYTES) == 0);
    assert(memcmp(copy->records + FM_MENU_RECORD_BYTES, extra_records, sizeof extra_records) == 0);
    assert(memcmp(copy->records + 3 * FM_MENU_RECORD_BYTES, stock_records[1], FM_MENU_RECORD_BYTES) == 0);
    assert(page.children == stock_rows);
    assert(page.records == &stock_records[0][0]);
    assert(stock_rows[0].key == 10 && stock_rows[0].child == &stock_child);
    assert(stock_rows[1].key == FM_MENU_END_KEY && stock_rows[1].child == NULL);
    for (unsigned int i = 0; i < FM_MENU_RECORD_BYTES; ++i) {
        assert(stock_records[0][i] == 0x11);
        assert(stock_records[1][i] == 0x22);
    }

    const struct fm_menu_row duplicates[] = {{.key = 20}, {.key = 20}};
    assert(fm_menu_shadow_append(&shadow, &page, duplicates, extra_records, 2) == -1);
    assert(fm_menu_shadow_map(&shadow, &page) == &page);
    assert(!fm_menu_shadow_owns(&shadow, copy));

    shadow.capacity = sizeof *copy;
    assert(fm_menu_shadow_append(&shadow, &page, extra_rows, extra_records, 2) == -1);
    assert(fm_menu_shadow_map(&shadow, &page) == &page);
    assert(!fm_menu_shadow_owns(&shadow, copy));
    return 0;
}
