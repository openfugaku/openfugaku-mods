#include <assert.h>
#include <string.h>

#include "fm_uilib_text.h"
#include "tether.h"

enum { ROWS = 6, WORDS = FM_MENU_RECORD_BYTES / sizeof(uint32_t) };

static bool enabled = true;
static int text_calls;
static unsigned int wireless = 0x1400;

bool FM_TetherEnabled(void)
{
    return enabled;
}

unsigned int FM_UilibText_publish(const uint16_t *const *text, size_t count)
{
    static const uint16_t short_text[] = u"WIRELESS...";
    static const uint16_t long_text[] = u"WIRELESS TETHER SHOOTING FIXED";
    assert(count == 2);
    assert(memcmp(text[0], short_text, sizeof short_text) == 0);
    assert(memcmp(text[1], long_text, sizeof long_text) == 0);
    ++text_calls;
    return wireless;
}

/* Model the stock list-info reader: find the setting below the page
 * returned by the registry, then count that child's rows and page size. */
static int read_list_info(const struct fm_menu_node *page, int setting, int *page_size)
{
    const struct fm_menu_row *row = page->children;
    for (; row->key != FM_MENU_END_KEY; ++row) {
        if (row->child && row->child->setting == setting) {
            *page_size = row->child->rows_per_page;
            return fm_menu_row_count(row->child);
        }
    }
    return 0;
}

int main(void)
{
    struct fm_menu_node stock;
    struct fm_menu_row parent_rows[10] = {
        [0] = {.key = 585},
        [5] = {.key = 590, .child = &stock},
        [9] = {.key = FM_MENU_END_KEY},
    };
    struct fm_menu_node parent = {.index = 135, .children = parent_rows};
    struct fm_menu_row stock_rows[5] = {
        {.key = 0}, {.key = 2}, {.key = 6}, {.key = FM_MENU_END_KEY}, {.key = FM_MENU_END_KEY},
    };
    uint32_t stock_records[5][WORDS] = {
        {[2] = 0x09d7, [4] = 0x09d5},
        {[2] = 0x0ebc, [4] = 0x0ebd, [11] = 0xf1234567},
        {[2] = 0x09da, [4] = 0x09d6},
    };
    memset(stock_records[3], 0xff, sizeof stock_records[3]);
    stock = (struct fm_menu_node){
        .index = 135, .setting = 0x209, .rows_per_page = 8, .ordinal = 559,
        .parent = &parent, .children = stock_rows, .records = (unsigned char *)stock_records,
    };
    const struct fm_menu_tether_occurrence occurrence = {&stock, &parent, 135, 0x209, 590};
    assert(fm_menu_tether_draw_parent(&parent, &stock, &occurrence) == &parent);
    assert(fm_menu_tether_draw_parent(&stock, &parent, &occurrence) == &stock);
    parent_rows[5].key = 589;
    assert(fm_menu_tether_draw_parent(&parent, &parent, &occurrence) == &parent);
    parent_rows[5].key = 590;
    stock_rows[3].key = 7;
    assert(fm_menu_tether_open(&stock, &parent, parent_rows, &occurrence) == &stock);
    stock_rows[3].key = FM_MENU_END_KEY;
    stock_rows[1].key = 1;
    assert(fm_menu_tether_open(&stock, &parent, parent_rows, &occurrence) == &stock);
    stock_rows[1].key = 2;
    stock_records[3][1] = 0;
    assert(fm_menu_tether_open(&stock, &parent, parent_rows, &occurrence) == &stock);
    stock_records[3][1] = UINT32_MAX;
    assert(text_calls == 0);

    wireless = 0;
    assert(fm_menu_tether_draw_parent(&parent, &parent, &occurrence) == &parent);
    wireless = 0x1400;
    struct fm_menu_node *draw = fm_menu_tether_draw_parent(&parent, &parent, &occurrence);
    assert(draw != &parent && draw->index == parent.index);
    assert(draw->parent == parent.parent && draw->records == parent.records);
    assert(draw->children[0].key == 585 && draw->children[9].key == FM_MENU_END_KEY);

    struct fm_menu_node *copy = fm_menu_tether_open(&stock, &parent, parent_rows, &occurrence);
    assert(copy != &stock && copy->parent == &parent && copy->ordinal == stock.ordinal);
    assert(draw->children[5].child == copy);

    struct fm_menu_row extended_rows[11];
    memcpy(extended_rows, parent_rows, sizeof parent_rows);
    extended_rows[9] = (struct fm_menu_row){.key = 0x24c};
    extended_rows[10] = parent_rows[9];
    struct fm_menu_node extended_parent = parent;
    extended_parent.children = extended_rows;
    assert(fm_menu_tether_parent_matches(&extended_parent, &occurrence));
    assert(fm_menu_tether_open(&stock, &extended_parent, extended_rows, &occurrence) == copy);
    ++extended_parent.ordinal;
    assert(fm_menu_tether_open(&stock, &extended_parent, extended_rows, &occurrence) == &stock);
    assert(fm_menu_tether_draw_parent(&parent, copy, &occurrence) == draw);
    assert(fm_menu_row_count(copy) == ROWS);
    const int keys[ROWS] = {0, 2, 3, 4, 5, 6};
    const uint32_t expected[3][WORDS] = {
        {[2] = 0x09d8, [4] = 0x0f36},
        {[2] = 0x09d9, [4] = 0x0f37},
        {[2] = 0x1400, [4] = 0x1401},
    };
    for (size_t i = 0; i < ROWS; ++i) {
        assert(copy->children[i].key == keys[i]);
        assert(copy->children[i].child == NULL);
    }
    assert(memcmp(copy->records, stock_records, 2 * FM_MENU_RECORD_BYTES) == 0);
    assert(memcmp(copy->records + 2 * FM_MENU_RECORD_BYTES, expected, sizeof expected) == 0);
    assert(memcmp(copy->records + 5 * FM_MENU_RECORD_BYTES, stock_records[2],
                  2 * FM_MENU_RECORD_BYTES) == 0);

    /* The stock count clips both draw loops. Give that reader the same
     * registry page as descriptor and caption lookup. */
    int page_size = 0;
    assert(read_list_info(&parent, 0x209, &page_size) == 3 && page_size == 8);
    const struct fm_menu_node *count_page = fm_menu_tether_draw_parent(&parent, copy, &occurrence);
    const int count = read_list_info(count_page, 0x209, &page_size);
    assert(count == ROWS && page_size == 8);
    const int parent_row = fm_menu_row_index(draw, 590);
    const struct fm_menu_node *descriptor_list = draw->children[parent_row].child;
    for (int row = 0; row < count; ++row)
        assert(descriptor_list->children[row].key == keys[row]);

    /* The renderer walks the returned registry parent, finds the setting
     * and scans for the key before selecting a 64-bit record field. */
    struct fm_menu_node *value_list = draw->children[fm_menu_row_index(draw, 590)].child;
    assert(value_list->setting == 0x209);
    for (int key = 3; key <= 5; ++key) {
        int row = fm_menu_row_index(value_list, key);
        assert(row == key - 1);
        uint64_t fields[3];
        memcpy(fields, value_list->records + row * FM_MENU_RECORD_BYTES, sizeof fields);
        assert(fields[1] == expected[key - 3][2]);
        assert(fields[2] == expected[key - 3][4]);
    }

    /* Back still uses the stock parent. Its value reader keeps the shadow
     * while the feature is visible, without changing the stock child link. */
    struct fm_menu_node *restored = copy->parent->children[5].child;
    assert(restored == &stock && fm_menu_row_count(restored) == 3);
    assert(fm_menu_tether_draw_parent(&parent, copy->parent, &occurrence) == draw);
    enabled = false;
    assert(fm_menu_tether_draw_parent(&parent, &parent, &occurrence) == &parent);
    assert(fm_menu_tether_open(restored, &parent, parent_rows, &occurrence) == restored);
    enabled = true;
    assert(fm_menu_tether_open(&stock, copy, stock_rows, &occurrence) == &stock);
    assert(fm_menu_tether_open(&stock, &parent, stock_rows, &occurrence) == &stock);
    stock.parent = copy;
    assert(fm_menu_tether_open(&stock, &parent, parent_rows, &occurrence) == &stock);
    stock.parent = &parent;
    assert(text_calls == 2);

    struct fm_menu_node output = {.ordinal = 1};
    struct fm_menu_row output_rows[ROWS + 1] = {{.key = 42}};
    unsigned char output_records[(ROWS + 1) * FM_MENU_RECORD_BYTES] = {42};
    const int stock_keys[] = {0, 2, 6};
    struct fm_menu_row extra[] = {{.key = 3}, {.key = 4}, {.key = 5}};
    assert(!fm_menu_insert_rows(&output, output_rows, output_records, ROWS,
                                &stock, stock_keys, 3, 2, extra, expected, 3));
    extra[0].key = 2;
    assert(!fm_menu_insert_rows(&output, output_rows, output_records, ROWS + 1,
                                &stock, stock_keys, 3, 2, extra, expected, 3));
    extra[0].key = 4;
    assert(!fm_menu_insert_rows(&output, output_rows, output_records, ROWS + 1,
                                &stock, stock_keys, 3, 2, extra, expected, 3));
    assert(output.ordinal == 1 && output_rows[0].key == 42 && output_records[0] == 42);
    assert(stock.children == stock_rows && stock.records == (unsigned char *)stock_records);
    assert(parent_rows[5].child == &stock);
    return 0;
}
