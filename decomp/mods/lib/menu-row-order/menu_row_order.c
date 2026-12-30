#include "fm_menu_row_order.h"

void FM_MenuRowOrder_copy(void *to, const void *from, size_t size)
{
    unsigned char *out = to;
    const unsigned char *in = from;
    while (size--)
        *out++ = *in++;
}

static int row_count(const struct FM_MenuRowOrderView *view, const void *node,
                     const void **out_rows)
{
    const void *rows = view->rows(node);
    if (out_rows)
        *out_rows = rows;
    if (!rows)
        return 0;
    for (unsigned int row = 0; row <= view->max_rows; row++) {
        if (view->key(rows, row) == view->end_key)
            return view->child(rows, row) ? -1 : (int)row;
    }
    return -1;
}

int FM_MenuRowOrder_rowCount(const struct FM_MenuRowOrderView *view, const void *node)
{
    return row_count(view, node, 0);
}

int FM_MenuRowOrder_rowIndex(const struct FM_MenuRowOrderView *view, const void *node, int key)
{
    const void *rows = 0;
    int count = row_count(view, node, &rows);
    for (int row = 0; row < count; row++)
        if (view->key(rows, (unsigned int)row) == key)
            return row;
    return -1;
}

void *FM_MenuRowOrder_page(const struct FM_MenuRowOrderView *view, void *root,
                           const int *path, unsigned int depth)
{
    void *node = root;
    if (depth > view->max_depth)
        return 0;
    for (unsigned int level = 0; node && level < depth; level++) {
        int row = FM_MenuRowOrder_rowIndex(view, node, path[level]);
        if (row < 0)
            return 0;
        node = view->child(view->rows(node), (unsigned int)row);
    }
    return node;
}

int FM_MenuRowOrder_orderRows(const struct FM_MenuRowOrderView *view, const void *page,
                              const int *order, unsigned int rows,
                              void *out_rows, unsigned char *out_records)
{
    const void *table = 0;
    const void *records = view->records(page);
    int count = row_count(view, page, &table);
    if (count <= 0 || (unsigned int)count > view->max_rows ||
        (unsigned int)count != rows || !records)
        return -1;
    for (int target = 0; target < count; target++) {
        for (int earlier = 0; earlier < target; earlier++)
            if (order[earlier] == order[target])
                return -1;
        int source = FM_MenuRowOrder_rowIndex(view, page, order[target]);
        if (source < 0)
            return -1;
        view->copy_row(out_rows, (unsigned int)target, table, (unsigned int)source);
        FM_MenuRowOrder_copy(out_records + (size_t)target * view->record_bytes,
                             (const unsigned char *)records + (size_t)source * view->record_bytes,
                             view->record_bytes);
    }
    view->copy_row(out_rows, (unsigned int)count, table, (unsigned int)count);
    return 0;
}
