#include "fm_menu_xp5.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const int rows[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5};
static const int acros[] = {21, 23, 22, 24};
static const int mono[] = {8, 10, 9, 11};

struct fixture {
    struct fm_menu_node main, acros, mono;
    struct fm_menu_row rows[15], acros_rows[5], mono_rows[5];
    unsigned char records[15][FM_MENU_RECORD_BYTES];
    unsigned char acros_records[5][FM_MENU_RECORD_BYTES], mono_records[5][FM_MENU_RECORD_BYTES];
};

static void node(struct fm_menu_node *out, int setting, struct fm_menu_node *parent,
                 struct fm_menu_row *children, unsigned char *records, const int *keys, int count)
{
    *out = (struct fm_menu_node){
        .kind = 3, .setting = setting, .parent = parent, .children = children, .records = records,
    };
    for (int i = 0; i < count; ++i) {
        children[i].key = keys[i];
        memset(records + i * FM_MENU_RECORD_BYTES, keys[i], FM_MENU_RECORD_BYTES);
    }
    children[count].key = FM_MENU_END_KEY;
    memset(records + count * FM_MENU_RECORD_BYTES, 255, FM_MENU_RECORD_BYTES);
}

static void check_records(const struct fm_menu_node *node)
{
    int size = fm_menu_row_count(node);
    assert(size > 0);
    for (int i = 0; i <= size; ++i) {
        unsigned char value = i == size ? 255 : node->children[i].key;
        for (size_t byte = 0; byte < FM_MENU_RECORD_BYTES; ++byte)
            assert(node->records[i * FM_MENU_RECORD_BYTES + byte] == value);
    }
}

static void check_occurrence(int setting)
{
    struct fixture fixture = {0};
    struct fm_menu_film_shadow copy;
    struct fm_menu_node *page = &copy.nodes[0];
    node(&fixture.main, setting, NULL, fixture.rows, fixture.records[0], rows, 14);
    node(&fixture.acros, setting + 1, &fixture.main, fixture.acros_rows,
         fixture.acros_records[0], acros, 4);
    node(&fixture.mono, setting + 2, &fixture.main, fixture.mono_rows,
         fixture.mono_records[0], mono, 4);
    fixture.rows[11].child = &fixture.acros;
    fixture.rows[12].child = &fixture.mono;

    const int settings[] = {setting, setting + 1, setting + 2};
    const int family_cursor[] = {23, 8};
    const uint32_t hidden = (1u << 0) | (1u << 20) | (1u << 7);
    const uint32_t protected = (1u << 1) | (1u << 23);
    assert(fm_menu_film_filter(&copy, &fixture.main, settings, hidden, protected, family_cursor));
    assert(fm_menu_row_count(page) == 12);
    assert(fm_menu_row_index(page, 0) == -1 && fm_menu_row_index(page, 7) == -1);
    int acros_row = fm_menu_row_index(page, 20);
    assert(acros_row >= 0);
    struct fm_menu_node *leaf = page->children[acros_row].child;
    assert(leaf->parent == page && fm_menu_row_count(leaf) == 1 && leaf->children[0].key == 23);
    assert(fm_menu_row_index(page, fixture.rows[13].key) == 11);
    check_records(page);
    check_records(leaf);
    check_records(&fixture.main);
    check_records(&fixture.acros);
    assert(fixture.rows[11].child == &fixture.acros && fixture.acros.parent == &fixture.main);

    assert(fm_menu_film_filter(&copy, &fixture.main, settings, UINT32_MAX, 1u << 8, family_cursor));
    assert(fm_menu_row_count(page) == 1 && page->children[0].key == 7);
    leaf = page->children[0].child;
    assert(leaf->parent == page && fm_menu_row_count(leaf) == 1 && leaf->children[0].key == 8);

    unsigned char before[sizeof copy];
    memcpy(before, &copy, sizeof before);
    assert(!fm_menu_film_filter(&copy, &fixture.main, settings, UINT32_MAX, 0, family_cursor));
    assert(!fm_menu_film_filter(&copy, &fixture.main, settings, 0, protected, family_cursor));
    const int unknown_cursor[] = {-1, -1};
    assert(!fm_menu_film_filter(&copy, &fixture.main, settings, hidden, protected, unknown_cursor));
    fixture.mono_records[4][13] = 0;
    assert(!fm_menu_film_filter(&copy, &fixture.main, settings, hidden, protected, family_cursor));
    assert(memcmp(before, &copy, sizeof before) == 0);
}

#define BIT(key) (1u << (key))
#define Q_INDEX 4
#define Q_ROOT_INDEX 4
static const int flat[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 8, 10, 9, 11, 5};
#define FLAT_ROWS ((int)(sizeof flat / sizeof flat[0]))

struct flat_fixture {
    struct fm_menu_node root, list;
    struct fm_menu_row rows[FLAT_ROWS + 1];
    unsigned char records[FLAT_ROWS + 1][FM_MENU_RECORD_BYTES];
};

static void flat_list(struct flat_fixture *fixture, int setting)
{
    *fixture = (struct flat_fixture){0};
    fixture->root = (struct fm_menu_node){.index = Q_ROOT_INDEX, .kind = 2, .setting = 10};
    node(&fixture->list, setting, &fixture->root, fixture->rows, fixture->records[0], flat, FLAT_ROWS);
    fixture->list.index = Q_INDEX;
    fixture->list.kind = 2;
    fixture->list.rows_per_page = 5;
}

static void poison(struct fm_menu_film_shadow *shadow)
{
    memset(shadow, 0xaa, sizeof *shadow);
}

static const unsigned char *poison_end(const struct fm_menu_film_shadow *shadow, int rows)
{
    /* The first byte past the last record the flat filter may write. */
    return shadow->records + (size_t)(rows + 1) * FM_MENU_RECORD_BYTES;
}

static void check_flat_keys(const struct fm_menu_node *page, const int *keys, int count)
{
    assert(fm_menu_row_count(page) == count);
    for (int i = 0; i < count; ++i)
        assert(page->children[i].key == keys[i] && !page->children[i].child);
    check_records(page);
}

static void check_flat_untouched(const struct fm_menu_film_shadow *shadow, int rows)
{
    const unsigned char *tail = poison_end(shadow, rows);
    for (const unsigned char *at = tail; at < shadow->records + sizeof shadow->records; ++at)
        assert(*at == 0xaa);
    for (size_t i = (size_t)rows + 1; i < sizeof shadow->rows / sizeof shadow->rows[0]; ++i)
        for (size_t byte = 0; byte < sizeof shadow->rows[i]; ++byte)
            assert(((const unsigned char *)&shadow->rows[i])[byte] == 0xaa);
    for (int n = 1; n < 3; ++n)
        for (size_t byte = 0; byte < sizeof shadow->nodes[n]; ++byte)
            assert(((const unsigned char *)&shadow->nodes[n])[byte] == 0xaa);
}

static void check_flat_filter(void)
{
    struct flat_fixture fixture;
    struct fm_menu_film_shadow copy;
    const int settings[] = {1993, 1994, 1995};
    const int cursor[] = {23, 8};
    flat_list(&fixture, 1993);
    poison(&copy);

    /* Two hidden families keep one protected ACROS variant, and hidden films
     * that are protected (current, an FS slot) stay on their stock rows. */
    uint32_t hidden = BIT(0) | BIT(20) | BIT(7) | BIT(17);
    uint32_t protected = BIT(22) | BIT(17);
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, hidden, protected, cursor));
    const int expected[] = {3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 22, 5};
    struct fm_menu_node *page = &copy.nodes[0];
    check_flat_keys(page, expected, 12);
    assert(page->index == Q_INDEX && page->kind == 2 && page->setting == 1993);
    assert(page->rows_per_page == 5 && page->parent == &fixture.root);
    assert(page->children == copy.rows && page->records == copy.records);
    assert(fm_menu_row_index(page, 0) == -1 && fm_menu_row_index(page, 21) == -1 &&
           fm_menu_row_index(page, 23) == -1 && fm_menu_row_index(page, 24) == -1);
    assert(fm_menu_row_index(page, 22) == 10 && fm_menu_row_index(page, 17) == 3);
    check_flat_untouched(&copy, 12);
    check_flat_keys(&fixture.list, flat, FLAT_ROWS);
    assert(fixture.list.children == fixture.rows && fixture.root.index == Q_ROOT_INDEX);

    /* Hiding a family by itself removes all four variants; the other family,
     * hidden films with no protection, and unknown bits are independent. */
    poison(&copy);
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, BIT(20), 0, cursor));
    const int no_acros[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 8, 10, 9, 11, 5};
    check_flat_keys(&copy.nodes[0], no_acros, 16);
    check_flat_untouched(&copy, 16);
    poison(&copy);
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, BIT(7), BIT(10), cursor));
    const int one_mono[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 10, 5};
    check_flat_keys(&copy.nodes[0], one_mono, 17);
    check_flat_untouched(&copy, 17);

    /* A leaf bit is not a family preference: hiding a variant key alone, or a
     * key that names no flat row, leaves every row. */
    poison(&copy);
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, BIT(21) | BIT(9) | BIT(24), 0, cursor));
    check_flat_keys(&copy.nodes[0], flat, FLAT_ROWS);
    check_flat_untouched(&copy, FLAT_ROWS);

    /* Everything hidden keeps only the protected rows: the current film and
     * the three FS slot films, whichever list position they have. */
    poison(&copy);
    protected = BIT(5) | BIT(8) | BIT(0) | BIT(24);
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, UINT32_MAX, protected, cursor));
    const int only[] = {0, 24, 8, 5};
    check_flat_keys(&copy.nodes[0], only, 4);
    check_flat_untouched(&copy, 4);
    poison(&copy);
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, UINT32_MAX, BIT(11), cursor));
    assert(fm_menu_row_count(&copy.nodes[0]) == 1 && copy.nodes[0].children[0].key == 11);

    /* The family cursor is a grouped-list input and plays no part here. */
    const int unknown_cursor[] = {-1, -1};
    assert(fm_menu_film_filter(&copy, &fixture.list, settings, BIT(20), 0, unknown_cursor));
    check_flat_keys(&copy.nodes[0], no_acros, 16);

    /* Refusals leave the shadow byte for byte as it was. */
    unsigned char before[sizeof copy];
    poison(&copy);
    memcpy(before, &copy, sizeof before);
    assert(!fm_menu_film_filter(&copy, &fixture.list, settings, 0, protected, cursor));
    assert(!fm_menu_film_filter(&copy, &fixture.list, settings, UINT32_MAX, 0, cursor));

    const int movie[] = {1996, 1997, 1998};
    assert(!fm_menu_film_filter(&copy, &fixture.list, movie, BIT(20), BIT(21), cursor));
    assert(!fm_menu_film_filter(&copy, NULL, settings, BIT(20), BIT(21), cursor));

    struct flat_fixture bad;
    flat_list(&bad, 1996);
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.rows[4].child = &fixture.list;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.rows[FLAT_ROWS].child = &fixture.list;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.records[FLAT_ROWS][5] = 0;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.rows[FLAT_ROWS].key = FM_MENU_END_KEY - 1;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.list.records = NULL;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.list.children = NULL;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.list.kind = 5;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    assert(memcmp(before, &copy, sizeof before) == 0);

    /* A list shorter or longer than the documented 20 rows is refused. */
    flat_list(&bad, 1993);
    bad.rows[FLAT_ROWS - 1].key = FM_MENU_END_KEY;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    flat_list(&bad, 1993);
    bad.rows[FLAT_ROWS].key = 5;
    assert(!fm_menu_film_filter(&copy, &bad.list, settings, BIT(20), BIT(21), cursor));
    assert(memcmp(before, &copy, sizeof before) == 0);
}

/* The stock Q-menu list is one order: the grouped list's order with each
 * family replaced by its sublist's variants in that sublist's order. Any other
 * order, a swapped pair, a duplicate or a movie film list is refused. */
static void check_flat_orders(void)
{
    struct flat_fixture fixture;
    struct fm_menu_film_shadow copy;
    unsigned char before[sizeof copy];
    const int settings[] = {1993, 1994, 1995};
    const int cursor[] = {21, 8};
    poison(&copy);
    memcpy(before, &copy, sizeof before);

    for (int pair = 0; pair + 1 < FLAT_ROWS; ++pair) {
        flat_list(&fixture, 1993);
        int key = fixture.rows[pair].key;
        fixture.rows[pair].key = fixture.rows[pair + 1].key;
        fixture.rows[pair + 1].key = key;
        assert(!fm_menu_film_filter(&copy, &fixture.list, settings, BIT(20) | BIT(7), BIT(21), cursor));
    }
    for (int row = 0; row < FLAT_ROWS; ++row) {
        flat_list(&fixture, 1993);
        fixture.rows[row].key = row ? fixture.rows[row - 1].key : fixture.rows[1].key;
        assert(!fm_menu_film_filter(&copy, &fixture.list, settings, BIT(20) | BIT(7), BIT(21), cursor));
    }

    /* The family variants in numeric order, and the grouped list's own order. */
    static const int numeric[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 22, 23, 24, 8, 9, 10, 11, 5};
    static const int grouped[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5};
    static const int moved[] = {5, 0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 8, 10, 9, 11};
    const int *orders[] = {numeric, grouped, moved};
    const int counts[] = {20, 14, 20};
    for (int i = 0; i < 3; ++i) {
        struct flat_fixture other = {0};
        other.root = (struct fm_menu_node){.index = Q_ROOT_INDEX, .kind = 2, .setting = 10};
        node(&other.list, 1993, &other.root, other.rows, other.records[0], orders[i], counts[i]);
        other.list.index = Q_INDEX;
        other.list.kind = 2;
        assert(!fm_menu_film_filter(&copy, &other.list, settings, BIT(20) | BIT(7), BIT(21), cursor));
    }
    assert(memcmp(before, &copy, sizeof before) == 0);

    /* Stock's order passes through every family combination. */
    flat_list(&fixture, 1993);
    for (unsigned int mask = 1; mask < 8; ++mask) {
        uint32_t hidden = ((mask & 1) ? BIT(20) : 0) | ((mask & 2) ? BIT(7) : 0) | ((mask & 4) ? BIT(0) : 0);
        assert(fm_menu_film_filter(&copy, &fixture.list, settings, hidden, 0, cursor));
        int expect = FLAT_ROWS - ((mask & 1) ? 4 : 0) - ((mask & 2) ? 4 : 0) - ((mask & 4) ? 1 : 0);
        assert(fm_menu_row_count(&copy.nodes[0]) == expect);
        check_records(&copy.nodes[0]);
    }
}

static void check_lookup(void)
{
    struct fixture grouped = {0};
    struct fm_menu_film_shadow copy;
    node(&grouped.main, 1993, NULL, grouped.rows, grouped.records[0], rows, 14);
    node(&grouped.acros, 1994, &grouped.main, grouped.acros_rows, grouped.acros_records[0], acros, 4);
    node(&grouped.mono, 1995, &grouped.main, grouped.mono_rows, grouped.mono_records[0], mono, 4);
    grouped.main.index = 129;
    grouped.acros.index = 145;
    grouped.mono.index = 146;
    grouped.rows[11].child = &grouped.acros;
    grouped.rows[12].child = &grouped.mono;
    const int settings[] = {1993, 1994, 1995};
    const int cursor[] = {23, 8};
    assert(fm_menu_film_filter(&copy, &grouped.main, settings, BIT(0), 0, cursor));
    struct fm_menu_node *page = &copy.nodes[0];
    assert(fm_menu_film_lookup(&copy, page, 129) == page);
    assert(fm_menu_film_lookup(&copy, &copy.nodes[1], 145) == &copy.nodes[1]);
    assert(fm_menu_film_lookup(&copy, &copy.nodes[2], 146) == &copy.nodes[2]);
    assert(fm_menu_film_lookup(&copy, page, 4) == NULL);
    assert(fm_menu_film_lookup(&copy, &grouped.main, 129) == NULL);
    assert(fm_menu_film_lookup(NULL, page, 129) == NULL);

    /* The flat list shares index 4 with the Q-menu root, which stock answers
     * for every lookup, also with the flat shadow active. */
    struct flat_fixture flat_fixture;
    flat_list(&flat_fixture, 1993);
    poison(&copy);
    assert(fm_menu_film_filter(&copy, &flat_fixture.list, settings, BIT(20), 0, cursor));
    assert(fm_menu_film_lookup(&copy, &copy.nodes[0], Q_INDEX) == NULL);
    assert(fm_menu_film_lookup(&copy, &copy.nodes[0], 129) == NULL);
    assert(fm_menu_film_lookup(&copy, &copy.nodes[0], 145) == NULL);
}

int main(void)
{
    check_flat_filter();
    check_flat_orders();
    check_lookup();
    check_occurrence(1993);
    check_occurrence(2006);
    check_occurrence(2009);
    check_occurrence(2012);
    puts("Four XP5 film picker occurrences, the flat Q-menu list and the shadow lookup checked");
}
