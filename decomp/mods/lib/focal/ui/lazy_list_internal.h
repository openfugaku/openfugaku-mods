#ifndef FOCAL_LAZY_LIST_INTERNAL_H
#define FOCAL_LAZY_LIST_INTERNAL_H

/* What the lazy list shares with its paging (list_paging.c). */

#include "focal_lazy_list.h"
#include "focal_row_window.h"
#include "ui_internal.h"

float Focal__LazyList_rowOffset(const struct Focal_LazyList *list, uint32_t index);
int Focal__LazyList_focusable(const struct Focal_LazyListProps *props, uint32_t index);

struct Focal_ListPaging {
    /* The page that holds row `index`. */
    struct Focal_RowRange (*page)(struct Focal_LazyList *list, uint32_t index);
    /* The list's length through its last page. */
    float (*length)(struct Focal_LazyList *list);
    /* Narrow the rows on screen, and where the motion rests, to pages. */
    void (*window)(struct Focal_LazyList *list, struct Focal_RowRange *visible,
                   struct Focal_RowRange *resting);
    /* Show a cell, or hide it where the page cuts it off. */
    void (*show)(struct Focal_UI *ui, const struct Focal_LazyList *list, uint16_t cell,
                 uint32_t row);
    /* Fade the rows cut off under a page in as it scrolls away, and out as it
     * arrives. The list starts at `start` in its scroll view. */
    void (*fade)(struct Focal_UI *ui, struct Focal_LazyList *list, float start);
};

#endif
