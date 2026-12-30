/* FujiMod's appearance settings (SET-UP > FUJIMOD SET-UP > Appearance) in
 * Focalized UI's theme: REC, SET-UP and PLAY COLOR are the red, blue and
 * green accents and their tab strips, and BACKGROUND COLOR tints every gray
 * at its own value (appearance_colors.c); BLACK makes the page behind
 * the rows and the title black. */
#include "appearance_colors.h"
#include "appearance_style.h"
#include "assets.h"
#include "fm_features.h"
#include "fm_event.h"
#include "focal_components.h"
#include "fujimod_setup_appearance.h"

/* Every field it sets comes from `base` and the settings, so a theme copied
 * from its base again is adjusted again (the X-T20 and X-T3 copy theirs). */
static void adjust(struct Focal_Theme *theme, const struct Focal_Theme *base)
{
#if defined(__arm__) && !defined(XP4_TARGET) && !defined(XPP_TARGET)
    /* This body keeps one theme: adjust it only when a setting changes. */
    static int applied[4] = {-2, -2, -2, -2};
#endif
    const int now[4] = {fujimod_setup_appearance_rec, fujimod_setup_appearance_setup,
                        fujimod_setup_appearance_play, fujimod_setup_appearance_background};
#if defined(__arm__) && !defined(XP4_TARGET) && !defined(XPP_TARGET)
    if (now[0] == applied[0] && now[1] == applied[1] && now[2] == applied[2] &&
        now[3] == applied[3]) return;
    for (unsigned int i = 0; i < 4u; ++i) applied[i] = now[i];
#endif
    const struct Focalized_ColorSettings colors = {now[0], now[1], now[2], now[3]};
    struct Focal_GroupedMenuStyle *shooting = &theme->grouped_menu;
    *shooting = Focalized_groupedMenuStyle(base);
    theme->group = shooting->group;
    /* Menu labels use text_size. Dense group content, such as the build's
     * mod inventory, keeps the group typography it was sized for. */
    theme->group.label_size = base->group.label_size;
    Focalized_applyColors(theme, base, &colors);
    theme->menu_title = &shooting->title;
}

static void initialize(void)
{
    Focalized_themeAdjust = adjust;
}
FM_ON(FM_BootScreenOn, initialize);

#if !defined(XPP_TARGET) && !defined(XP4_TARGET)
FM_FEATURE("FOCALIZED UI");
#endif
