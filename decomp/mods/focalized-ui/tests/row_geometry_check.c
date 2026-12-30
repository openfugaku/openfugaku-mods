#include "focal_components.h"
#include <assert.h>
#include <math.h>

#include "utest.h"

static int *check_result;

UTEST(row_geometry, density_and_font_size)
{
    check_result = utest_result;
    struct Focal_Theme theme = Focal_Theme_x100vi;
    ASSERT_TRUE(theme.text_size == 35 && theme.rows_per_page == 7.5f);
    ASSERT_TRUE(theme.title_height == 48 && theme.tab_height == 53 && theme.guide_height == 48);
    float row = Focal_Row_height(&theme, 480);
    ASSERT_TRUE(row == 57.0f);   /* floor(432 / 7.5): rows are whole pixels */
    theme.text_size = 24;
    ASSERT_TRUE(Focal_Row_height(&theme, 480) == row);
    theme.text_size = 42;
    ASSERT_TRUE(Focal_Row_height(&theme, 480) == row);
    theme.rows_per_page = 9;
    ASSERT_TRUE(Focal_Row_height(&theme, 480) == 48);
    ASSERT_TRUE(theme.text_size == 42 && theme.title_height == 48);
    ASSERT_TRUE(Focal_Row_height(&Focal_Theme_x100vi, 600) == 73.0f);
}

UTEST_MAIN()
