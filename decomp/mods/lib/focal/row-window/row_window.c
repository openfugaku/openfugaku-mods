#include "focal_row_window.h"

uint32_t Focal_Rows_at(const struct Focal_Rows *rows, float position)
{
    uint32_t low = 0, high = rows->count;
    if (!rows->offset) {
        const float row = position / rows->length;
        if (!(row > 0.0f)) return 0;
        if (row >= (float)high) return high;
        return (uint32_t)row;
    }
    while (low < high) {
        const uint32_t middle = low + (high - low) / 2u;
        if (Focal_Rows_offset(rows, middle + 1u) <= position) low = middle + 1u;
        else high = middle;
    }
    return low;
}

struct Focal_RowRange Focal_Rows_in(const struct Focal_Rows *rows, float start, float end)
{
    struct Focal_RowRange range = {Focal_Rows_at(rows, start), Focal_Rows_at(rows, end)};
    if (range.end < rows->count && Focal_Rows_offset(rows, range.end) < end) ++range.end;
    if (range.end < range.first) range.end = range.first;
    return range;
}

struct Focal_RowRange Focal_RowRange_wanted(struct Focal_RowRange visible,
                                            struct Focal_RowRange motion, uint32_t ahead,
                                            uint32_t count)
{
    struct Focal_RowRange range = {visible.first < motion.first ? visible.first : motion.first,
                                   visible.end > motion.end ? visible.end : motion.end};
    range.first = range.first > ahead ? range.first - ahead : 0;
    range.end = count - range.end > ahead ? range.end + ahead : count;
    return range;
}

static struct Focal_RowRange run(uint32_t first, uint32_t end)
{
    return (struct Focal_RowRange){first, end > first ? end : first};
}

/* The rows of `a` outside `b`: those before it and those after it. */
static void outside(struct Focal_RowRange a, struct Focal_RowRange b, struct Focal_RowRange out[2])
{
    if (b.first >= b.end) {
        out[0] = run(a.first, a.end);
        out[1] = run(a.end, a.end);
        return;
    }
    out[0] = run(a.first, a.end < b.first ? a.end : b.first);
    out[1] = run(a.first > b.end ? a.first : b.end, a.end);
}

struct Focal_RowChange Focal_RowRange_change(struct Focal_RowRange from, struct Focal_RowRange to)
{
    struct Focal_RowChange change;
    outside(to, from, change.entering);
    outside(from, to, change.leaving);
    return change;
}
