/* While movies record as F-Log these shooting rows do not reach the log
 * picture: stock's menu shows them disabled, their values kept. */
#include <string.h>
#include "x70mod.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_layout.h"
#include "../../include/fm_development_movie_log.h"

#if defined(XPP_MENU_ROW_GREY) && defined(FM_XPP_NATIVE_FOCAL_MENU)
int FM_Development_movieLogActive(void);

static int log_greys(unsigned int property, unsigned int value)
{
    static const char *const rows[] = {
        "clarity_item", "color_chrome_effect_item", "color_chrome_blue_item", "d_range_priority_item"};
    const char *name;
    unsigned int i;
    if (property != XPP_MENUCOM_PROPERTY || !FM_Development_movieLogActive())
        return 0;
    if (value == XPP_TONE_CURVE_ROW_HIGHLIGHT || value == XPP_TONE_CURVE_ROW_SHADOW)
        return 1;
    name = xpp_menu_row_identity(value);
    for (i = 0; name && i < sizeof rows / sizeof rows[0]; ++i)
        if (!strcmp(name, rows[i]))
            return 1;
    return 0;
}
XPP_MENU_ROW_RULE(f_log_greyed_rows, log_greys, 0);

/* The tone rows are greyed and show 0, the value the log picture uses. Only here, beside the rule that greys them:
 * where nothing greys the rows they open, so they show the stored values. */
int FM_Development_movieLogTonesNeutral(void)
{
    return FM_Development_movieLogActive();
}
#endif
