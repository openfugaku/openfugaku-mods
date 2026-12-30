#ifndef FOCAL_ROW_WINDOW_H
#define FOCAL_ROW_WINDOW_H

/* Row windowing: which rows of a list a scroll view's window touches, which
 * rows are worth having around it, and which rows a move of that window
 * adds and removes. Positions are along the list's axis, in the list's own
 * coordinates. The lazy list's cells and the adjustment list's declared rows
 * are both windowed here. */

#include <stdint.h>

/* The rows of a list: every row `length` long, or starting where `offset`
 * says, with offset(count) the list's end. Offsets increase. */
struct Focal_Rows {
    uint32_t count;
    float length;
    float (*offset)(const void *context, uint32_t index);
    const void *context;
};

/* Rows first..end - 1. */
struct Focal_RowRange {
    uint32_t first, end;
};

static inline float Focal_Rows_offset(const struct Focal_Rows *rows, uint32_t index)
{
    return rows->offset ? rows->offset(rows->context, index) : (float)index * rows->length;
}

static inline float Focal_Rows_extent(const struct Focal_Rows *rows, uint32_t index)
{
    return rows->offset ? rows->offset(rows->context, index + 1u) - rows->offset(rows->context, index) :
        rows->length;
}

/* The row holding `position`, count past the end. */
uint32_t Focal_Rows_at(const struct Focal_Rows *rows, float position);
/* The rows [start, end) touches. */
struct Focal_RowRange Focal_Rows_in(const struct Focal_Rows *rows, float start, float end);

static inline int Focal_RowRange_has(struct Focal_RowRange range, uint32_t row)
{
    return row >= range.first && row < range.end;
}

/* The rows worth having: those visible, those where the motion is headed,
 * and `ahead` more on each side, within `count`. */
struct Focal_RowRange Focal_RowRange_wanted(struct Focal_RowRange visible,
                                            struct Focal_RowRange motion, uint32_t ahead,
                                            uint32_t count);

/* What moving a window from `from` to `to` does: the rows that enter (in
 * `to`, not `from`) and leave (in `from`, not `to`), each as the run before
 * the other window and the run after it. Empty runs have first == end. */
struct Focal_RowChange {
    struct Focal_RowRange entering[2], leaving[2];
};
struct Focal_RowChange Focal_RowRange_change(struct Focal_RowRange from, struct Focal_RowRange to);

#endif
