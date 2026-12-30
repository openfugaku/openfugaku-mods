/* The look the menu opens in (../../xt3_menu_style.c), built once for a target whose stock menus are a menu
 * tree and once for one without: before the card's settings are read, and when they name no style or one
 * this build does not know, it is FOCALIZED_XT3_STYLE_DEFAULT; a saved style is kept, STOCK included, and
 * a saved X100VI reads as STOCK without the tree. */
#include "../../xt3_menu_style.c"
#include "utest.h"
#include <string.h>

static int saves;
/* The menu tree draws every look (xt3_menu_tree.c); without it there is STOCK alone (xt3_tree_none.c). */
int Focalized_xt3StyleCount(void) { return EXPECTED_STYLE + 1; }
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, int now)
{
    (void)file, (void)now;
    ++saves;
}

/* lib/settings/json.c's, without its report to the camera log. */
int x70_json_parse(struct x70_json *doc, const char *text, int length, jsmntok_t *tokens, int capacity)
{
    return FM_JsonParse(doc, text, length, tokens, capacity, 0);
}

static int decoded(const char *text)
{
    xt3_style = 1 - EXPECTED_STYLE;
    return style_decode(text, (int)strlen(text)) == 1 ? Focalized_xt3StyleGet() : -1;
}

UTEST(menu_style, default_and_saved_styles)
{
    ASSERT_EQ(Focalized_xt3StyleGet(), EXPECTED_STYLE);
    ASSERT_EQ(decoded("{}"), EXPECTED_STYLE);
    ASSERT_EQ(decoded("{\"style\":\"x200\"}"), EXPECTED_STYLE);
    ASSERT_EQ(decoded("{\"style\":\"stock\"}"), FOCALIZED_XT3_STYLE_STOCK);
    ASSERT_EQ(decoded("{\"style\":\"x100vi\"}"), EXPECTED_STYLE);
    ASSERT_EQ(decoded("["), -1);
    ASSERT_EQ(xt3_style, 1 - EXPECTED_STYLE);
    Focalized_xt3StyleSet(EXPECTED_STYLE);
    ASSERT_EQ(saves, 1);
    ASSERT_EQ(Focalized_xt3StyleGet(), EXPECTED_STYLE);
}

UTEST_MAIN()
