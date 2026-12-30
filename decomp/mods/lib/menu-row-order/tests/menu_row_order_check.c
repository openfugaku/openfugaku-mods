#include <assert.h>
#include <string.h>
#include "fm_menu_row_order.h"

#define MAX_ROWS 4
#define MAX_DEPTH 2
#define RECORD_BYTES 3
#define END_KEY 0x7ffffffe

struct test_node;
struct test_row {
    int key;
    int reserved;
    struct test_node *child;
};
struct test_node {
    struct test_row *children;
    unsigned char *records;
};

static const void *node_rows(const void *node)
{
    return ((const struct test_node *)node)->children;
}

static int row_key(const void *rows, unsigned int row)
{
    return ((const struct test_row *)rows)[row].key;
}

static void *row_child(const void *rows, unsigned int row)
{
    return ((const struct test_row *)rows)[row].child;
}

static const void *node_records(const void *node)
{
    return ((const struct test_node *)node)->records;
}

static void copy_row(void *out_rows, unsigned int target,
                     const void *rows, unsigned int source)
{
    ((struct test_row *)out_rows)[target] = ((const struct test_row *)rows)[source];
}

static const struct FM_MenuRowOrderView view = {
    MAX_ROWS, MAX_DEPTH, RECORD_BYTES, END_KEY,
    node_rows, row_key, row_child, node_records, copy_row,
};

int main(void)
{
    unsigned char from[5] = {1, 2, 3, 4, 5};
    unsigned char to[5] = {0};
    FM_MenuRowOrder_copy(to, from, sizeof to);
    assert(memcmp(to, from, sizeof to) == 0);

    struct test_node leaf = {0};
    struct test_row page_rows[] = {
        {.key = 4, .reserved = 4, .child = &leaf},
        {.key = 5, .reserved = 5},
        {.key = 6, .reserved = 6},
        {.key = END_KEY},
    };
    unsigned char page_records[3 * RECORD_BYTES] = {
        0x40, 0x41, 0x42,
        0x50, 0x51, 0x52,
        0x60, 0x61, 0x62,
    };
    struct test_node page = {page_rows, page_records};
    struct test_node other = {0};
    struct test_row root_rows[] = {
        {.key = 1, .reserved = 1, .child = &page},
        {.key = 2, .reserved = 2, .child = &other},
        {.key = END_KEY},
    };
    struct test_node root = {root_rows, 0};

    assert(FM_MenuRowOrder_rowCount(&view, &page) == 3);
    assert(FM_MenuRowOrder_rowCount(&view, &leaf) == 0);
    assert(FM_MenuRowOrder_rowIndex(&view, &page, 5) == 1);
    assert(FM_MenuRowOrder_rowIndex(&view, &page, 7) == -1);
    assert(FM_MenuRowOrder_rowIndex(&view, &leaf, 4) == -1);

    struct test_row missing_end[] = {
        {.key = 1}, {.key = 2}, {.key = 3}, {.key = 4}, {.key = 5}, {.key = 6},
    };
    struct test_node broken = {missing_end, 0};
    assert(FM_MenuRowOrder_rowCount(&view, &broken) == -1);
    struct test_row end_child[] = {
        {.key = 1},
        {.key = END_KEY, .child = &leaf},
    };
    struct test_node invalid = {end_child, 0};
    assert(FM_MenuRowOrder_rowCount(&view, &invalid) == -1);

    assert(FM_MenuRowOrder_page(&view, &root, (const int[]){1}, 0) == &root);
    assert(FM_MenuRowOrder_page(&view, &root, (const int[]){1}, 1) == &page);
    assert(FM_MenuRowOrder_page(&view, &root, (const int[]){1, 4}, 2) == &leaf);
    assert(FM_MenuRowOrder_page(&view, &root, (const int[]){1, 5}, 2) == 0);
    assert(FM_MenuRowOrder_page(&view, &root, (const int[]){9}, 1) == 0);
    assert(FM_MenuRowOrder_page(&view, &root, (const int[]){1, 4, 1}, 3) == 0);

    const int order[3] = {6, 4, 5};
    struct test_row output[4];
    unsigned char records[4 * RECORD_BYTES];
    memset(output, 0, sizeof output);
    memset(records, 0, sizeof records);
    assert(FM_MenuRowOrder_orderRows(&view, &page, order, 3, output, records) == 0);
    assert(output[0].key == 6 && output[0].reserved == 6 && !output[0].child);
    assert(output[1].key == 4 && output[1].reserved == 4 && output[1].child == &leaf);
    assert(output[2].key == 5 && output[2].reserved == 5 && !output[2].child);
    assert(output[3].key == END_KEY && !output[3].child);
    const unsigned char expected[] = {
        0x60, 0x61, 0x62,
        0x40, 0x41, 0x42,
        0x50, 0x51, 0x52,
    };
    assert(memcmp(records, expected, sizeof expected) == 0);

    const int duplicate[3] = {4, 4, 5};
    assert(FM_MenuRowOrder_orderRows(&view, &page, duplicate, 3, output, records) == -1);
    const int missing[3] = {4, 5, 7};
    assert(FM_MenuRowOrder_orderRows(&view, &page, missing, 3, output, records) == -1);
    const int wrong_count[2] = {4, 5};
    assert(FM_MenuRowOrder_orderRows(&view, &page, wrong_count, 2, output, records) == -1);
    assert(FM_MenuRowOrder_orderRows(&view, &page, wrong_count, 0, output, records) == -1);

    struct test_node no_records = {page_rows, 0};
    const int plain[3] = {4, 5, 6};
    assert(FM_MenuRowOrder_orderRows(&view, &no_records, plain, 3, output, records) == -1);
    assert(FM_MenuRowOrder_orderRows(&view, &leaf, plain, 3, output, records) == -1);

    struct test_row full_rows[] = {
        {.key = 1}, {.key = 2}, {.key = 3}, {.key = 4}, {.key = END_KEY},
    };
    unsigned char full_records[4 * RECORD_BYTES] = {0};
    struct test_node full = {full_rows, full_records};
    struct test_row full_output[5];
    const int full_order[4] = {4, 3, 2, 1};
    assert(FM_MenuRowOrder_orderRows(&view, &full, full_order, 4, full_output, records) == 0);
    assert(full_output[4].key == END_KEY);
    return 0;
}
