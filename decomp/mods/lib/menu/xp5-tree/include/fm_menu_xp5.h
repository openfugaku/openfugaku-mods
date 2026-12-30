/* X-Processor 5 stock menu tree (LP64) and the row-order edit both menu edit
 * implementations apply. Layout located by tools/bringup/locators/menu_tree64.py:
 * node 0x38 bytes (parent +0x18, children +0x20, records +0x28, ordinal +0x30),
 * child rows {int key; node *} ending with key 0x7ffffffe, records 0x60 bytes. */
#ifndef FM_MENU_XP5_H
#define FM_MENU_XP5_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FM_MENU_END_KEY 0x7ffffffe
#define FM_MENU_RECORD_BYTES 0x60
#define FM_MENU_MAX_ROWS 64
#define FM_MENU_MAX_DEPTH 8

struct fm_menu_row;
struct fm_menu_node {
    int index;
    int kind;
    int setting;
    int rows_per_page;
    int flags;
    int reserved;
    struct fm_menu_node *parent;
    struct fm_menu_row *children;
    unsigned char *records;
    unsigned short ordinal;
};
struct fm_menu_row {
    int key;
    int reserved;
    struct fm_menu_node *child;
};

_Static_assert(sizeof(void *) == 8, "LP64 menu tree");
_Static_assert(offsetof(struct fm_menu_node, parent) == 0x18, "node parent");
_Static_assert(offsetof(struct fm_menu_node, children) == 0x20, "node children");
_Static_assert(offsetof(struct fm_menu_node, records) == 0x28, "node records");
_Static_assert(offsetof(struct fm_menu_node, ordinal) == 0x30, "node ordinal");
_Static_assert(sizeof(struct fm_menu_node) == 0x38, "node size");
_Static_assert(sizeof(struct fm_menu_row) == 16, "child row size");

/* A page reached from a root by child keys, and its rows in the new order.
 * `order` names every stock key of the page exactly once. */
struct fm_menu_order {
    const int *path;
    unsigned int depth;
    const int *order;
    unsigned int rows;
};

/* Byte copy for the edit libraries (freestanding, no libc). */
void fm_menu_copy_bytes(void *to, const void *from, size_t size);
/* Row count of a node, or -1 when its child table lacks an end row. */
int fm_menu_row_count(const struct fm_menu_node *node);
/* Index of the row with key, or -1. */
int fm_menu_row_index(const struct fm_menu_node *node, int key);
/* The page an order edits, or NULL when its path does not resolve. */
struct fm_menu_node *fm_menu_order_page(const struct fm_menu_order *order, struct fm_menu_node *root);
/* Write the page's rows and records in the order's key order into rows/records
 * (rows has count + 1 entries for the end row). Returns 0, or -1 when the order
 * does not name every stock key exactly once. */
int fm_menu_order_rows(const struct fm_menu_order *order, const struct fm_menu_node *page,
                       struct fm_menu_row *rows, unsigned char *records);

/* Insert leaf rows before the given stock row, preserving the record and
 * child terminators. Capacity counts both arrays, including the terminator.
 * A mismatch leaves all output buffers untouched. */
bool fm_menu_insert_rows(struct fm_menu_node *copy, struct fm_menu_row *rows,
                         unsigned char *records, size_t capacity,
                         const struct fm_menu_node *stock, const int *keys,
                         size_t count, size_t before,
                         const struct fm_menu_row *added, const void *added_records,
                         size_t additions);

#define FM_FILM_ROWS 14
#define FM_FILM_FILTER_ROWS 4
#define FM_FILM_FLAT_ROWS 20
#define FM_FILM_GROUPED_KIND 3
#define FM_FILM_FLAT_KIND 2

struct fm_menu_film_shadow {
    struct fm_menu_node nodes[3];
    struct fm_menu_row rows[FM_FILM_ROWS + 1 + 2 * (FM_FILM_FILTER_ROWS + 1)];
    _Alignas(16) unsigned char records[(FM_FILM_ROWS + 1 + 2 * (FM_FILM_FILTER_ROWS + 1)) * FM_MENU_RECORD_BYTES];
};

_Static_assert(FM_FILM_FLAT_ROWS <= FM_FILM_ROWS + 1 + 2 * (FM_FILM_FILTER_ROWS + 1) - 1,
               "flat film list fits the shadow rows");

/* Validate every node and record terminator before writing a shadow. The
 * grouped lists (kind 3) keep ACROS and MONOCHROME in sublists; the flat Q-menu
 * list (kind 2) holds all 20 rows in `nodes[0]`, and `settings[0]` is its
 * setting. */
bool fm_menu_film_filter(struct fm_menu_film_shadow *, const struct fm_menu_node *,
                               const int settings[3], uint32_t hidden, uint32_t protected,
                               const int family_cursor[2]);

/* The shadow node a stock registry lookup of `index` should answer while
 * `active` is one of the shadow's nodes, or NULL to leave the lookup to stock. */
struct fm_menu_node *fm_menu_film_lookup(struct fm_menu_film_shadow *,
                                         const struct fm_menu_node *active, int index);

#endif
