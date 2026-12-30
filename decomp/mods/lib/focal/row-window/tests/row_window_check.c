/* Host checks for row windowing: row lookup with fixed and varying rows,
 * the wanted window, and the rows a window move adds and removes. */
#include "focal_row_window.h"
#include "utest.h"

static const float starts[] = {0, 10, 30, 35, 75, 100};

static float offset(const void *context, uint32_t index)
{
    return ((const float *)context)[index];
}

#define RANGE(f, e) ((struct Focal_RowRange){(f), (e)})

static int same(struct Focal_RowRange a, struct Focal_RowRange b)
{
    return a.first == b.first && a.end == b.end;
}

static int empty(struct Focal_RowRange a) { return a.first == a.end; }

UTEST(row_window, fixed_rows)
{
    const struct Focal_Rows rows = {.count = 10, .length = 20};
    EXPECT_EQ(60.0f, Focal_Rows_offset(&rows, 3));
    EXPECT_EQ(20.0f, Focal_Rows_extent(&rows, 9));
    EXPECT_EQ(0u, Focal_Rows_at(&rows, -5));
    EXPECT_EQ(2u, Focal_Rows_at(&rows, 59.9f));
    EXPECT_EQ(3u, Focal_Rows_at(&rows, 60));
    EXPECT_EQ(10u, Focal_Rows_at(&rows, 500));
    EXPECT_TRUE(same(RANGE(2, 5), Focal_Rows_in(&rows, 45, 100)));
    EXPECT_TRUE(same(RANGE(2, 6), Focal_Rows_in(&rows, 45, 101)));
    EXPECT_TRUE(same(RANGE(8, 10), Focal_Rows_in(&rows, 170, 400)));
    EXPECT_TRUE(same(RANGE(10, 10), Focal_Rows_in(&rows, 300, 400)));
}

UTEST(row_window, varying_rows)
{
    const struct Focal_Rows rows = {.count = 5, .offset = offset, .context = starts};
    EXPECT_EQ(5.0f, Focal_Rows_extent(&rows, 2));
    EXPECT_EQ(0u, Focal_Rows_at(&rows, 9.9f));
    EXPECT_EQ(2u, Focal_Rows_at(&rows, 30));
    EXPECT_EQ(3u, Focal_Rows_at(&rows, 74));
    EXPECT_EQ(5u, Focal_Rows_at(&rows, 100));
    EXPECT_TRUE(same(RANGE(1, 4), Focal_Rows_in(&rows, 12, 75)));
    EXPECT_TRUE(same(RANGE(1, 5), Focal_Rows_in(&rows, 12, 76)));
}

UTEST(row_window, wanted_joins_motion_and_reaches_ahead)
{
    EXPECT_TRUE(same(RANGE(3, 15), Focal_RowRange_wanted(RANGE(5, 9), RANGE(8, 13), 2, 40)));
    EXPECT_TRUE(same(RANGE(0, 12), Focal_RowRange_wanted(RANGE(1, 9), RANGE(1, 9), 3, 12)));
    EXPECT_TRUE(same(RANGE(5, 9), Focal_RowRange_wanted(RANGE(5, 9), RANGE(5, 9), 0, 9)));
}

UTEST(row_window, change_names_rows_entering_and_leaving)
{
    struct Focal_RowChange c = Focal_RowRange_change(RANGE(4, 10), RANGE(7, 14));
    EXPECT_TRUE(empty(c.entering[0]));
    EXPECT_TRUE(same(RANGE(10, 14), c.entering[1]));
    EXPECT_TRUE(same(RANGE(4, 7), c.leaving[0]));
    EXPECT_TRUE(empty(c.leaving[1]));

    c = Focal_RowRange_change(RANGE(4, 10), RANGE(2, 12));
    EXPECT_TRUE(same(RANGE(2, 4), c.entering[0]));
    EXPECT_TRUE(same(RANGE(10, 12), c.entering[1]));
    EXPECT_TRUE(empty(c.leaving[0]) && empty(c.leaving[1]));

    c = Focal_RowRange_change(RANGE(4, 10), RANGE(20, 23));
    EXPECT_TRUE(same(RANGE(20, 23), c.entering[1]) || same(RANGE(20, 23), c.entering[0]));
    EXPECT_TRUE(same(RANGE(4, 10), c.leaving[0]));
    EXPECT_TRUE(empty(c.leaving[1]));

    c = Focal_RowRange_change(RANGE(0, 0), RANGE(3, 6));
    EXPECT_TRUE(same(RANGE(3, 6), c.entering[0]));
    EXPECT_TRUE(empty(c.entering[1]));
    EXPECT_TRUE(empty(c.leaving[0]) && empty(c.leaving[1]));

    c = Focal_RowRange_change(RANGE(3, 6), RANGE(3, 3));
    EXPECT_TRUE(same(RANGE(3, 6), c.leaving[0]));
    EXPECT_TRUE(empty(c.entering[0]) && empty(c.entering[1]));
}

UTEST_MAIN()
