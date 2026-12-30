/* Rectangle and rectangle-list math; the contract is in include/fm_rect.h.
 * Nothing here allocates. */
#include "fm_rect.h"

/* Pieces of an added rectangle waiting to be placed in a disjoint set. */
#define PENDING_PIECES 64u

unsigned int FM_Rect_subtract(struct FM_Rect r, struct FM_Rect cut,
                              struct FM_Rect pieces[4])
{
    unsigned int count = 0;
    struct FM_Rect in = FM_Rect_intersect(r, cut);
    if (FM_Rect_empty(r)) return 0;
    if (FM_Rect_empty(in)) {
        pieces[0] = r;
        return 1;
    }
    if (r.top < in.top) pieces[count++] = (struct FM_Rect){r.left, r.top, r.right, in.top};
    if (in.bottom < r.bottom) pieces[count++] = (struct FM_Rect){r.left, in.bottom, r.right, r.bottom};
    if (r.left < in.left) pieces[count++] = (struct FM_Rect){r.left, in.top, in.left, in.bottom};
    if (in.right < r.right) pieces[count++] = (struct FM_Rect){in.right, in.top, r.right, in.bottom};
    return count;
}

struct FM_Rect FM_Rects_bounds(const struct FM_Rect *set, unsigned int count)
{
    struct FM_Rect all = {0, 0, 0, 0};
    unsigned int i;
    if (count) all = set[0];
    for (i = 1; i < count; ++i) all = FM_Rect_join(all, set[i]);
    return all;
}

/* Whether `a` and `b` share an edge of equal span, so their union is exactly
 * their two areas. */
static int joinable(struct FM_Rect a, struct FM_Rect b)
{
    return (a.left == b.left && a.right == b.right &&
            (a.bottom == b.top || b.bottom == a.top)) ||
        (a.top == b.top && a.bottom == b.bottom &&
         (a.right == b.left || b.right == a.left));
}

/* Collapse the set, the pieces still waiting and `piece` into one rectangle. */
static unsigned int collapse(struct FM_Rect *set, unsigned int count,
                             const struct FM_Rect *pending, unsigned int waiting,
                             struct FM_Rect piece)
{
    unsigned int i;
    for (i = 0; i < waiting; ++i) piece = FM_Rect_join(piece, pending[i]);
    for (i = 0; i < count; ++i) piece = FM_Rect_join(piece, set[i]);
    set[0] = piece;
    return 1;
}

unsigned int FM_Rects_addDisjoint(struct FM_Rect *set, unsigned int count,
                                  unsigned int capacity, struct FM_Rect r)
{
    struct FM_Rect pending[PENDING_PIECES];
    unsigned int waiting = 0, i;
    if (FM_Rect_empty(r)) return count;
    pending[waiting++] = r;
    while (waiting) {
        struct FM_Rect piece = pending[--waiting];
        for (i = 0; i < count && !FM_Rect_overlaps(set[i], piece); ++i) {}
        if (i < count) {
            if (waiting + 4u > PENDING_PIECES)
                return collapse(set, count, pending, waiting, piece);
            waiting += FM_Rect_subtract(piece, set[i], pending + waiting);
            continue;
        }
        for (i = 0; i < count && !joinable(set[i], piece); ++i) {}
        if (i < count) {
            set[i] = FM_Rect_join(set[i], piece);
            continue;
        }
        if (count == capacity)
            return collapse(set, count, pending, waiting, piece);
        set[count++] = piece;
    }
    return count;
}

unsigned int FM_Rects_include(struct FM_Rect *set, unsigned int count,
                              unsigned int capacity, struct FM_Rect r)
{
    unsigned int i;
    for (i = 0; i < count;) {
        const struct FM_Rect old = set[i];
        if (FM_Rect_contains(old, r)) return count;
        /* An L-shaped union stays two members: covering it whole would
         * cover its empty corner too. */
        if (!FM_Rect_contains(r, old) &&
            !(r.left == old.left && r.right == old.right &&
              r.top <= old.bottom && r.bottom >= old.top) &&
            !(r.top == old.top && r.bottom == old.bottom &&
              r.left <= old.right && r.right >= old.left)) {
            ++i;
            continue;
        }
        r = FM_Rect_join(r, old);
        set[i] = set[--count];
        i = 0;
    }
    if (count == capacity) return 0;
    set[count++] = r;
    return count;
}

static uint32_t area(struct FM_Rect r)
{
    return FM_Rect_empty(r) ? 0u : (uint32_t)(r.right - r.left) * (uint32_t)(r.bottom - r.top);
}

unsigned int FM_Rects_addNearest(struct FM_Rect *set, unsigned int count,
                                 unsigned int capacity, struct FM_Rect r)
{
    unsigned int i, j, first = 0, second = count;
    uint32_t least = UINT32_MAX;
    for (i = 0; i < count; ++i)
        if (FM_Rect_contains(set[i], r)) return count;
    if (count < capacity) {
        set[count++] = r;
        return count;
    }
    /* `r` is member `count` of the pairs. */
    for (i = 0; i < count; ++i)
        for (j = i + 1; j <= count; ++j) {
            const struct FM_Rect other = j < count ? set[j] : r;
            const uint32_t extra = area(FM_Rect_join(set[i], other)) - area(set[i]) -
                (area(other) - area(FM_Rect_intersect(set[i], other)));
            if (extra >= least) continue;
            least = extra;
            first = i;
            second = j;
        }
    set[first] = FM_Rect_join(set[first], second < count ? set[second] : r);
    if (second < count) set[second] = r;
    return count;
}

unsigned int FM_Rects_subtract(struct FM_Rect *out, unsigned int capacity,
                               const struct FM_Rect *in, unsigned int count,
                               struct FM_Rect cut)
{
    struct FM_Rect parts[4];
    unsigned int used = 0, i, n, j;
    for (i = 0; i < count; ++i) {
        n = FM_Rect_subtract(in[i], cut, parts);
        if (used + n > capacity) return FM_RECTS_FULL;
        for (j = 0; j < n; ++j) out[used++] = parts[j];
    }
    return used;
}
