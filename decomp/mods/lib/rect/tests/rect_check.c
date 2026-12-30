/* Host checks for lib/rect: single rectangles, the disjoint damage set, the
 * covering export set and list subtraction. */
#include "fm_rect.h"
#include "utest.h"

#define RECT(l, t, r, b) ((struct FM_Rect){(l), (t), (r), (b)})

static long area_of(const struct FM_Rect *set, unsigned int count)
{
    long total = 0;
    for (unsigned int i = 0; i < count; ++i)
        if (!FM_Rect_empty(set[i]))
            total += (long)(set[i].right - set[i].left) * (set[i].bottom - set[i].top);
    return total;
}

static int disjoint(const struct FM_Rect *set, unsigned int count)
{
    for (unsigned int i = 0; i < count; ++i)
        for (unsigned int j = i + 1; j < count; ++j)
            if (FM_Rect_overlaps(set[i], set[j])) return 0;
    return 1;
}

UTEST(rect, single_rectangles)
{
    struct FM_Rect a = RECT(0, 0, 10, 10), b = RECT(5, 5, 20, 20);
    EXPECT_TRUE(FM_Rect_equal(FM_Rect_intersect(a, b), RECT(5, 5, 10, 10)));
    EXPECT_TRUE(FM_Rect_equal(FM_Rect_join(a, b), RECT(0, 0, 20, 20)));
    EXPECT_TRUE(FM_Rect_overlaps(a, b));
    /* Edges are exclusive: touching rectangles do not overlap. */
    EXPECT_FALSE(FM_Rect_overlaps(a, RECT(10, 0, 20, 10)));
    EXPECT_TRUE(FM_Rect_empty(FM_Rect_intersect(a, RECT(10, 0, 20, 10))));
    EXPECT_TRUE(FM_Rect_empty(RECT(3, 3, 3, 9)));
    EXPECT_TRUE(FM_Rect_contains(a, RECT(2, 2, 10, 10)));
    EXPECT_FALSE(FM_Rect_contains(a, b));
}

UTEST(rect, boxes_store_empty_as_zeros)
{
    int16_t box[4] = {1, 2, 3, 4};
    FM_Rect_toBox(box, RECT(8, 2, 4, 9));
    EXPECT_EQ(0, box[0] | box[1] | box[2] | box[3]);
    FM_Rect_toBox(box, RECT(-4, 2, 300, 9));
    EXPECT_TRUE(FM_Rect_equal(FM_Rect_fromBox(box), RECT(-4, 2, 300, 9)));
}

UTEST(rect, subtract_leaves_four_sides)
{
    struct FM_Rect pieces[4];
    unsigned int n = FM_Rect_subtract(RECT(0, 0, 30, 30), RECT(10, 10, 20, 20), pieces);
    ASSERT_EQ(4u, n);
    EXPECT_TRUE(FM_Rect_equal(pieces[0], RECT(0, 0, 30, 10)));
    EXPECT_TRUE(FM_Rect_equal(pieces[1], RECT(0, 20, 30, 30)));
    EXPECT_TRUE(FM_Rect_equal(pieces[2], RECT(0, 10, 10, 20)));
    EXPECT_TRUE(FM_Rect_equal(pieces[3], RECT(20, 10, 30, 20)));
    EXPECT_EQ(1u, FM_Rect_subtract(RECT(0, 0, 5, 5), RECT(5, 0, 9, 9), pieces));
    EXPECT_TRUE(FM_Rect_equal(pieces[0], RECT(0, 0, 5, 5)));
    EXPECT_EQ(0u, FM_Rect_subtract(RECT(2, 2, 4, 4), RECT(0, 0, 9, 9), pieces));
    EXPECT_EQ(0u, FM_Rect_subtract(RECT(2, 2, 2, 4), RECT(5, 5, 9, 9), pieces));
}

UTEST(rect, disjoint_set_adds_only_uncovered_parts)
{
    struct FM_Rect set[8];
    unsigned int n = FM_Rects_addDisjoint(set, 0, 8, RECT(0, 0, 10, 10));
    n = FM_Rects_addDisjoint(set, n, 8, RECT(5, 5, 15, 15));
    EXPECT_TRUE(disjoint(set, n));
    EXPECT_EQ(175, area_of(set, n));
    /* Covered damage adds nothing; empty damage adds nothing. */
    EXPECT_EQ(n, FM_Rects_addDisjoint(set, n, 8, RECT(1, 1, 4, 4)));
    EXPECT_EQ(n, FM_Rects_addDisjoint(set, n, 8, RECT(1, 1, 1, 4)));
}

UTEST(rect, disjoint_set_joins_equal_edges)
{
    struct FM_Rect set[4];
    unsigned int n = FM_Rects_addDisjoint(set, 0, 4, RECT(0, 0, 10, 10));
    n = FM_Rects_addDisjoint(set, n, 4, RECT(0, 10, 10, 20));
    n = FM_Rects_addDisjoint(set, n, 4, RECT(10, 0, 20, 20));
    ASSERT_EQ(1u, n);
    EXPECT_TRUE(FM_Rect_equal(set[0], RECT(0, 0, 20, 20)));
}

UTEST(rect, disjoint_set_collapses_past_capacity)
{
    struct FM_Rect set[2];
    unsigned int n = FM_Rects_addDisjoint(set, 0, 2, RECT(0, 0, 2, 2));
    n = FM_Rects_addDisjoint(set, n, 2, RECT(10, 10, 12, 12));
    n = FM_Rects_addDisjoint(set, n, 2, RECT(30, 0, 32, 2));
    ASSERT_EQ(1u, n);
    EXPECT_TRUE(FM_Rect_equal(set[0], RECT(0, 0, 32, 12)));
}

UTEST(rect, covering_set_keeps_l_shapes_apart)
{
    struct FM_Rect set[4];
    unsigned int n = FM_Rects_include(set, 0, 4, RECT(0, 0, 8, 100));
    n = FM_Rects_include(set, n, 4, RECT(0, 0, 200, 16));
    EXPECT_EQ(2u, n);
    /* Contained: absorbed. Same columns and touching: joined. */
    EXPECT_EQ(2u, FM_Rects_include(set, n, 4, RECT(0, 8, 8, 40)));
    n = FM_Rects_include(set, n, 4, RECT(0, 100, 8, 120));
    ASSERT_EQ(2u, n);
    EXPECT_TRUE(FM_Rect_equal(set[1], RECT(0, 0, 8, 120)) ||
                FM_Rect_equal(set[0], RECT(0, 0, 8, 120)));
    /* A rectangle containing members absorbs them all. */
    n = FM_Rects_include(set, n, 4, RECT(0, 0, 200, 200));
    ASSERT_EQ(1u, n);
    EXPECT_TRUE(FM_Rect_equal(set[0], RECT(0, 0, 200, 200)));
}

UTEST(rect, covering_set_overflow_returns_zero)
{
    struct FM_Rect set[2];
    unsigned int n = FM_Rects_include(set, 0, 2, RECT(0, 0, 8, 8));
    n = FM_Rects_include(set, n, 2, RECT(16, 16, 24, 24));
    EXPECT_EQ(0u, FM_Rects_include(set, n, 2, RECT(40, 40, 48, 48)));
}

UTEST(rect, nearest_set_keeps_distant_members_apart)
{
    struct FM_Rect set[2];
    unsigned int n = FM_Rects_addNearest(set, 0, 2, RECT(0, 0, 10, 10));
    n = FM_Rects_addNearest(set, n, 2, RECT(500, 400, 510, 410));
    ASSERT_EQ(2u, n);
    /* One inside a member adds nothing; one beside a member joins it. */
    n = FM_Rects_addNearest(set, n, 2, RECT(2, 2, 8, 8));
    EXPECT_TRUE(n == 2 && FM_Rect_equal(set[0], RECT(0, 0, 10, 10)));
    n = FM_Rects_addNearest(set, n, 2, RECT(505, 400, 530, 410));
    EXPECT_TRUE(n == 2 && FM_Rect_equal(set[0], RECT(0, 0, 10, 10)) &&
                FM_Rect_equal(set[1], RECT(500, 400, 530, 410)));
    /* A new distant one: the two old ones were nearer each other. */
    set[1] = RECT(20, 0, 30, 10);
    n = FM_Rects_addNearest(set, n, 2, RECT(600, 300, 640, 340));
    EXPECT_TRUE(n == 2 && FM_Rect_equal(set[0], RECT(0, 0, 30, 10)) &&
                FM_Rect_equal(set[1], RECT(600, 300, 640, 340)));
    n = FM_Rects_addNearest(set, 1, 1, RECT(40, 0, 50, 10));
    EXPECT_TRUE(n == 1 && FM_Rect_equal(set[0], RECT(0, 0, 50, 10)));
}

UTEST(rect, list_subtract_and_overflow)
{
    struct FM_Rect in[1] = {RECT(0, 0, 30, 30)}, out[4];
    EXPECT_EQ(4u, FM_Rects_subtract(out, 4, in, 1, RECT(10, 10, 20, 20)));
    EXPECT_TRUE(disjoint(out, 4));
    EXPECT_EQ(800, area_of(out, 4));
    EXPECT_EQ(FM_RECTS_FULL, FM_Rects_subtract(out, 3, in, 1, RECT(10, 10, 20, 20)));
    EXPECT_TRUE(FM_Rect_equal(FM_Rects_bounds(out, 0), RECT(0, 0, 0, 0)));
}

UTEST_MAIN()
