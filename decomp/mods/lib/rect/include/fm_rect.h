#ifndef FM_RECT_H
#define FM_RECT_H
/* Screen and content rectangles and lists of them: every clip, damage and
 * cover computation in the renderers and displays uses these, so a fix to
 * rectangle math lands once. A rectangle is [left, right) x [top, bottom);
 * one whose right is not past its left, or bottom past its top, is empty.
 * Retained structures store rectangles as int16_t boxes {left, top, right,
 * bottom}; convert at the edge with FM_Rect_fromBox and FM_Rect_toBox. */
#include <stdint.h>

struct FM_Rect { int left, top, right, bottom; };

/* The predicates and conversions are inline: the renderers call them for
 * every layer and quad of a frame. */
static inline int FM_Rect_empty(struct FM_Rect r)
{
    return r.left >= r.right || r.top >= r.bottom;
}

static inline int FM_Rect_overlaps(struct FM_Rect a, struct FM_Rect b)
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

static inline int FM_Rect_contains(struct FM_Rect outer, struct FM_Rect inner)
{
    return outer.left <= inner.left && outer.top <= inner.top &&
        inner.right <= outer.right && inner.bottom <= outer.bottom;
}

static inline int FM_Rect_equal(struct FM_Rect a, struct FM_Rect b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

/* The area both cover; empty when they do not overlap. */
static inline struct FM_Rect FM_Rect_intersect(struct FM_Rect a, struct FM_Rect b)
{
    return (struct FM_Rect){a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
                            a.right < b.right ? a.right : b.right,
                            a.bottom < b.bottom ? a.bottom : b.bottom};
}

/* The bounding rectangle of both, empty or not. */
static inline struct FM_Rect FM_Rect_join(struct FM_Rect a, struct FM_Rect b)
{
    return (struct FM_Rect){a.left < b.left ? a.left : b.left, a.top < b.top ? a.top : b.top,
                            a.right > b.right ? a.right : b.right,
                            a.bottom > b.bottom ? a.bottom : b.bottom};
}
/* The pieces of `r` outside `cut`, at most four: above, below, left, right.
 * `r` itself when they do not overlap; none when `r` is empty. */
unsigned int FM_Rect_subtract(struct FM_Rect r, struct FM_Rect cut,
                              struct FM_Rect pieces[4]);

static inline struct FM_Rect FM_Rect_fromBox(const int16_t box[4])
{
    return (struct FM_Rect){box[0], box[1], box[2], box[3]};
}

/* An empty rectangle is stored as all zeros. */
static inline void FM_Rect_toBox(int16_t box[4], struct FM_Rect r)
{
    if (FM_Rect_empty(r)) r = (struct FM_Rect){0, 0, 0, 0};
    box[0] = (int16_t)r.left;
    box[1] = (int16_t)r.top;
    box[2] = (int16_t)r.right;
    box[3] = (int16_t)r.bottom;
}

/* The bounding rectangle of set[0..count), empty when count is 0. */
struct FM_Rect FM_Rects_bounds(const struct FM_Rect *set, unsigned int count);

/* Add `r` to the disjoint set[0..count) and return the new count. Only the
 * parts of it no member covers are added, and a part that extends a member
 * along a shared edge of equal span joins it. Past `capacity`, which is at
 * least 1, everything collapses into one bounding rectangle. */
unsigned int FM_Rects_addDisjoint(struct FM_Rect *set, unsigned int count,
                                  unsigned int capacity, struct FM_Rect r);

/* Add the non-empty `r` to the covering set[0..count), whose members may
 * overlap, and return the new count. A member that contains `r` absorbs it;
 * `r` absorbs members it contains or extends along an edge of equal span
 * that touches or overlaps them, so no gap between two members is ever
 * covered. Return 0 when the result no longer fits in `capacity`; the
 * caller then covers the set's bounds. */
unsigned int FM_Rects_include(struct FM_Rect *set, unsigned int count,
                              unsigned int capacity, struct FM_Rect r);

/* Add the non-empty `r` to the set[0..count), whose members may overlap, and
 * return the new count. A member that contains `r` absorbs it; past
 * `capacity`, at least 1, the two whose union covers the fewest pixels
 * neither covers join, so two far apart stay two. Coordinates are 16-bit. */
unsigned int FM_Rects_addNearest(struct FM_Rect *set, unsigned int count,
                                 unsigned int capacity, struct FM_Rect r);

/* Write in[0..count) minus `cut` to out and return the count, or
 * FM_RECTS_FULL when more than `capacity` pieces would be needed. */
#define FM_RECTS_FULL 0xffffffffu
unsigned int FM_Rects_subtract(struct FM_Rect *out, unsigned int capacity,
                               const struct FM_Rect *in, unsigned int count,
                               struct FM_Rect cut);

#endif
