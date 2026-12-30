#include "fm_menu_xp5.h"
#include "fm_menu_row_order.h"

static const void *node_rows(const void *node)
{
    return ((const struct fm_menu_node *)node)->children;
}

static int row_key(const void *rows, unsigned int row)
{
    return ((const struct fm_menu_row *)rows)[row].key;
}

static void *row_child(const void *rows, unsigned int row)
{
    return ((const struct fm_menu_row *)rows)[row].child;
}

static const void *node_records(const void *node)
{
    return ((const struct fm_menu_node *)node)->records;
}

static void copy_row(void *out_rows, unsigned int target,
                     const void *rows, unsigned int source)
{
    ((struct fm_menu_row *)out_rows)[target] = ((const struct fm_menu_row *)rows)[source];
}

static const struct FM_MenuRowOrderView tree_view = {
    .max_rows = FM_MENU_MAX_ROWS,
    .max_depth = FM_MENU_MAX_DEPTH,
    .record_bytes = FM_MENU_RECORD_BYTES,
    .end_key = FM_MENU_END_KEY,
    .rows = node_rows,
    .key = row_key,
    .child = row_child,
    .records = node_records,
    .copy_row = copy_row,
};

void fm_menu_copy_bytes(void *to, const void *from, size_t size)
{
    FM_MenuRowOrder_copy(to, from, size);
}

int fm_menu_row_count(const struct fm_menu_node *node)
{
    return FM_MenuRowOrder_rowCount(&tree_view, node);
}

int fm_menu_row_index(const struct fm_menu_node *node, int key)
{
    return FM_MenuRowOrder_rowIndex(&tree_view, node, key);
}

struct fm_menu_node *fm_menu_order_page(const struct fm_menu_order *order, struct fm_menu_node *root)
{
    return FM_MenuRowOrder_page(&tree_view, root, order->path, order->depth);
}

int fm_menu_order_rows(const struct fm_menu_order *order, const struct fm_menu_node *page,
                       struct fm_menu_row *rows, unsigned char *records)
{
    return FM_MenuRowOrder_orderRows(&tree_view, page, order->order, order->rows, rows, records);
}

static bool matches(const struct fm_menu_node *node, int kind, int setting,
                    const int *keys, int count)
{
    if (!node || node->setting != setting || node->kind != kind || !node->records || !node->children)
        return false;
    for (int i = 0; i < count; ++i)
        if (node->children[i].key != keys[i])
            return false;
    if (node->children[count].key != FM_MENU_END_KEY || node->children[count].child)
        return false;
    const unsigned char *terminal = node->records + (size_t)count * FM_MENU_RECORD_BYTES;
    for (size_t i = 0; i < FM_MENU_RECORD_BYTES; ++i)
        if (terminal[i] != 0xff)
            return false;
    return true;
}

bool fm_menu_insert_rows(struct fm_menu_node *copy, struct fm_menu_row *rows,
                         unsigned char *records, size_t capacity,
                         const struct fm_menu_node *stock, const int *keys,
                         size_t count, size_t before,
                         const struct fm_menu_row *added, const void *added_records,
                         size_t additions)
{
    if (!count || count > FM_MENU_MAX_ROWS || !additions ||
        additions > FM_MENU_MAX_ROWS - count || before > count ||
        capacity <= count + additions || !stock ||
        !matches(stock, stock->kind, stock->setting, keys, (int)count))
        return false;

    for (size_t i = 0; i < count; ++i)
        if (stock->children[i].child || keys[i] == FM_MENU_END_KEY)
            return false;
    for (size_t i = 0; i < additions; ++i) {
        if (added[i].child || added[i].key == FM_MENU_END_KEY)
            return false;
        for (size_t j = 0; j < count; ++j)
            if (added[i].key == keys[j])
                return false;
        for (size_t j = 0; j < i; ++j)
            if (added[i].key == added[j].key)
                return false;
    }

    size_t prefix = before;
    size_t suffix = count - before + 1;
    fm_menu_copy_bytes(rows, stock->children, prefix * sizeof *rows);
    fm_menu_copy_bytes(rows + before, added, additions * sizeof *rows);
    fm_menu_copy_bytes(rows + before + additions, stock->children + before, suffix * sizeof *rows);
    fm_menu_copy_bytes(records, stock->records, prefix * FM_MENU_RECORD_BYTES);
    fm_menu_copy_bytes(records + before * FM_MENU_RECORD_BYTES,
                       added_records, additions * FM_MENU_RECORD_BYTES);
    fm_menu_copy_bytes(records + (before + additions) * FM_MENU_RECORD_BYTES,
                       stock->records + before * FM_MENU_RECORD_BYTES, suffix * FM_MENU_RECORD_BYTES);
    *copy = *stock;
    copy->children = rows;
    copy->records = records;
    return true;
}

#define BIT(key) (UINT32_C(1) << (key))

static void compact(struct fm_menu_node *copy, const struct fm_menu_node *stock,
                    struct fm_menu_row *rows, unsigned char *records, int count, uint32_t kept)
{
    *copy = *stock;
    copy->children = rows;
    copy->records = records;
    int target = 0;
    for (int i = 0; i <= count; ++i) {
        if (i == count || (kept & BIT(stock->children[i].key))) {
            rows[target] = stock->children[i];
            fm_menu_copy_bytes(records + (size_t)target * FM_MENU_RECORD_BYTES,
                stock->records + (size_t)i * FM_MENU_RECORD_BYTES, FM_MENU_RECORD_BYTES);
            ++target;
        }
    }
}

/* The Q menu lists every film, ACROS and MONOCHROME variants included, as one
 * flat list. A family preference hides its four variants, and a protected
 * variant stays on its own. The copy fits the grouped shadow's rows. */
static bool flat_filter(struct fm_menu_film_shadow *shadow, const struct fm_menu_node *stock,
                        int setting, uint32_t hidden, uint32_t protected)
{
    static const int flat_keys[FM_FILM_FLAT_ROWS] = {
        0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 8, 10, 9, 11, 5,
    };
    if (!hidden || !matches(stock, FM_FILM_FLAT_KIND, setting, flat_keys, FM_FILM_FLAT_ROWS))
        return false;

    uint32_t kept = 0;
    for (size_t row = 0; row < FM_FILM_FLAT_ROWS; ++row) {
        int key = flat_keys[row];
        int group = key >= 21 && key <= 24 ? 20 : key >= 8 && key <= 11 ? 7 : key;
        if (stock->children[row].child)
            return false;
        if (!(hidden & BIT(group)) || (protected & BIT(key)))
            kept |= BIT(key);
    }
    if (!kept)
        return false;
    compact(&shadow->nodes[0], stock, shadow->rows, shadow->records, FM_FILM_FLAT_ROWS, kept);
    return true;
}

bool fm_menu_film_filter(struct fm_menu_film_shadow *shadow,
                              const struct fm_menu_node *stock, const int settings[3],
                              uint32_t hidden, uint32_t protected, const int family_cursor[2])
{
    static const int families[2][FM_FILM_FILTER_ROWS] = {{21, 23, 22, 24}, {8, 10, 9, 11}};
    static const int main_keys[FM_FILM_ROWS] = {
        0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5,
    };
    if (stock && stock->kind == FM_FILM_FLAT_KIND)
        return flat_filter(shadow, stock, settings[0], hidden, protected);
    if (!hidden || !matches(stock, FM_FILM_GROUPED_KIND, settings[0], main_keys, FM_FILM_ROWS))
        return false;

    const struct fm_menu_node *children[2] = {0};
    uint32_t main_kept = 0;
    uint32_t family_kept[2] = {0};
    for (size_t row = 0; row < FM_FILM_ROWS; ++row) {
        int key = main_keys[row];
        bool hide = (hidden & BIT(key)) != 0;
        const struct fm_menu_node *child = stock->children[row].child;
        if (key == 20 || key == 7) {
            size_t family = key == 20 ? 0 : 1;
            if (!matches(child, FM_FILM_GROUPED_KIND, settings[family + 1], families[family],
                         FM_FILM_FILTER_ROWS) ||
                child->parent != stock)
                return false;
            children[family] = child;
            for (size_t i = 0; i < FM_FILM_FILTER_ROWS; ++i) {
                if (child->children[i].child)
                    return false;
                uint32_t leaf = BIT(families[family][i]);
                if (!hide || (protected & leaf))
                    family_kept[family] |= leaf;
            }
            if (family_kept[family]) {
                /* Stock's initial sublist key can be a remembered filter. */
                int cursor = family_cursor[family];
                if (hide) {
                    if (fm_menu_row_index(child, cursor) < 0)
                        return false;
                    family_kept[family] |= BIT(cursor);
                }
                main_kept |= BIT(key);
            }
        } else {
            if (child)
                return false;
            if (!hide || (protected & BIT(key)))
                main_kept |= BIT(key);
        }
    }
    if (!main_kept)
        return false;

    compact(&shadow->nodes[0], stock, shadow->rows, shadow->records, FM_FILM_ROWS, main_kept);
    for (size_t family = 0; family < 2; ++family) {
        if (!family_kept[family])
            continue;
        size_t start = FM_FILM_ROWS + 1 + family * (FM_FILM_FILTER_ROWS + 1);
        struct fm_menu_node *copy = &shadow->nodes[family + 1];
        compact(copy, children[family], shadow->rows + start,
                shadow->records + start * FM_MENU_RECORD_BYTES, FM_FILM_FILTER_ROWS, family_kept[family]);
        copy->parent = &shadow->nodes[0];
        int row = fm_menu_row_index(&shadow->nodes[0], family == 0 ? 20 : 7);
        shadow->rows[row].child = copy;
    }
    return true;
}

struct fm_menu_node *fm_menu_film_lookup(struct fm_menu_film_shadow *shadow,
                                         const struct fm_menu_node *active, int index)
{
    if (!shadow || (active != &shadow->nodes[0] && active != &shadow->nodes[1] &&
                    active != &shadow->nodes[2]))
        return 0;
    struct fm_menu_node *main = &shadow->nodes[0];
    /* A flat list shares its index with the Q-menu root, which stock answers. */
    if (main->kind == FM_FILM_FLAT_KIND)
        return 0;
    if (index == main->index)
        return main;
    for (int row = 0; main->children[row].key != FM_MENU_END_KEY; ++row) {
        struct fm_menu_node *child = main->children[row].child;
        if (child && index == child->index)
            return child;
    }
    return 0;
}
