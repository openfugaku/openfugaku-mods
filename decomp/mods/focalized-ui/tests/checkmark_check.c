#include "focal_components.h"
#include <assert.h>

#include "utest.h"

static int *check_result;

static int same_color(Clay_Color left, Clay_Color right)
{
    return left.r == right.r && left.g == right.g &&
        left.b == right.b && left.a == right.a;
}

UTEST(checkmark, style_maps_row_text_and_menu_accent)
{
    check_result = utest_result;
    const struct Focal_Theme *theme = &Focal_Theme_x100vi;
    struct Focal_CheckmarkStyle popup = Focal_Checkmark_style(
        theme, theme->text_size, FOCAL_ACCENT_BLUE, FOCAL_CHECKMARK_ACCENT);
    struct Focal_CheckmarkStyle picker = Focal_Checkmark_style(
        theme, theme->picker.name_size, FOCAL_ACCENT_RED, FOCAL_CHECKMARK_ACCENT);
    ASSERT_TRUE(popup.size == (unsigned int)(theme->text_size *
        theme->checkmark_text_ratio + 0.5f));
    ASSERT_TRUE(picker.size == (unsigned int)(theme->picker.name_size *
        theme->checkmark_text_ratio + 0.5f));
    ASSERT_TRUE(popup.size != picker.size);
    ASSERT_TRUE(same_color(popup.color, theme->accent_blue));
    ASSERT_TRUE(same_color(picker.color, theme->accent_red));

    ASSERT_TRUE(same_color(Focal_Checkmark_style(theme, 28, FOCAL_ACCENT_GREEN,
        FOCAL_CHECKMARK_ACCENT).color, theme->accent_green));
    ASSERT_TRUE(same_color(Focal_Checkmark_style(theme, 28, FOCAL_ACCENT_BLUE,
        FOCAL_CHECKMARK_CONTRAST).color, theme->text));

    struct Focal_Theme adjusted = *theme;
    adjusted.checkmark_text_ratio = 0.5f;
    ASSERT_TRUE(Focal_Checkmark_style(&adjusted, 18, FOCAL_ACCENT_BLUE,
        FOCAL_CHECKMARK_ACCENT).size == 9);
    ASSERT_TRUE(Focal_Checkmark_style(&adjusted, 34, FOCAL_ACCENT_BLUE,
        FOCAL_CHECKMARK_ACCENT).size == 17);
}

UTEST_MAIN()
