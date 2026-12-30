/* Menu page row tables: row count, key lookup, path resolution and ordering
 * over an opaque tree. The caller supplies the node and row layout through
 * the view callbacks; the library owns no storage. */
#ifndef FM_MENU_ROW_ORDER_H
#define FM_MENU_ROW_ORDER_H

#include <stddef.h>

struct FM_MenuRowOrderView;

/* A caller-described menu tree. A node has a row table (or none) whose int
 * keys end at end_key with a row that has no child, and records of
 * record_bytes bytes each (or none). Each row may link to a child node. */
struct FM_MenuRowOrderView {
    unsigned int max_rows;
    unsigned int max_depth;
    unsigned int record_bytes;
    int end_key;
    const void *(*rows)(const void *node);
    int (*key)(const void *rows, unsigned int row);
    void *(*child)(const void *rows, unsigned int row);
    const void *(*records)(const void *node);
    void (*copy_row)(void *out_rows, unsigned int target,
                     const void *rows, unsigned int source);
};

/* Freestanding byte copy. */
void FM_MenuRowOrder_copy(void *to, const void *from, size_t size);

/* Row count of a node, or -1 when its child table lacks an end row or the
 * end row has a child. A node without a row table has 0 rows. */
int FM_MenuRowOrder_rowCount(const struct FM_MenuRowOrderView *view, const void *node);

/* Index of the row with key, or -1. */
int FM_MenuRowOrder_rowIndex(const struct FM_MenuRowOrderView *view, const void *node, int key);

/* The node reached from root by depth child keys, or NULL when the path does
 * not resolve. */
void *FM_MenuRowOrder_page(const struct FM_MenuRowOrderView *view, void *root,
                           const int *path, unsigned int depth);

/* Write the page's rows and records in the order's key order into out_rows
 * and out_records (out_rows has count + 1 entries for the end row). Returns
 * 0, or -1 when the order does not name every key once or the page has no
 * records. */
int FM_MenuRowOrder_orderRows(const struct FM_MenuRowOrderView *view, const void *page,
                              const int *order, unsigned int rows,
                              void *out_rows, unsigned char *out_records);

#endif
