/* Shared FILM EFFECT summary for XPP layouts that group the still effects. */
#include "x70mod.h"
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#endif
#include "x70_menu.h"
#include "film_effects_group.h"

#if defined(XPP_MENU_LAYOUT) && defined(XPP_MENU_IQ_PAGES)
#define WEAK __attribute__((weak))
extern volatile int halation_strength WEAK, mist_grade WEAK, light_leaks_level WEAK;
extern volatile int borders_enabled WEAK, negative_enabled WEAK, date_stamp_on WEAK;
#ifdef FM_XT20_STOCK_MENU
extern volatile int effects_shuffle_on WEAK, tone_vignette WEAK, tone_rolloff WEAK;
extern volatile int tone_shadow WEAK, tone_highlight WEAK;
#endif
static const struct xpp_menu_text effect_values[] = {
    {XPP_MENU_TEXT_MAGIC, "OFF"}, {XPP_MENU_TEXT_MAGIC, "1 ON"}, {XPP_MENU_TEXT_MAGIC, "2 ON"},
    {XPP_MENU_TEXT_MAGIC, "3 ON"}, {XPP_MENU_TEXT_MAGIC, "4 ON"}, {XPP_MENU_TEXT_MAGIC, "5 ON"},
    {XPP_MENU_TEXT_MAGIC, "6 ON"},
#ifdef FM_XT20_STOCK_MENU
    {XPP_MENU_TEXT_MAGIC, "7 ON"}, {XPP_MENU_TEXT_MAGIC, "8 ON"},
    {XPP_MENU_TEXT_MAGIC, "9 ON"}, {XPP_MENU_TEXT_MAGIC, "10 ON"},
#endif
};
static unsigned int active_effects(void)
{
    unsigned int count = (&halation_strength && halation_strength != 0)
         + (&mist_grade && mist_grade != 0)
         + (&light_leaks_level && light_leaks_level != 0)
         + (&borders_enabled && borders_enabled == 1)
         + (&negative_enabled && negative_enabled == 1)
         + (&date_stamp_on && date_stamp_on == 1);
#ifdef FM_XT20_STOCK_MENU
    count += (&effects_shuffle_on && effects_shuffle_on != 0)
          + (&tone_vignette && tone_vignette != 0)
          + (&tone_rolloff && tone_rolloff != 0)
          + ((&tone_shadow && tone_shadow != 0) || (&tone_highlight && tone_highlight != 0));
#endif
    return count;
}

unsigned int FM_XppFilmEffects_summary(const struct xpp_menu_item *item)
{
    (void)item;
    return XPP_MENU_TEXT_WORD(effect_values[active_effects()]);
}

#ifdef FM_XT20_STOCK_MENU
static const char *const quick_effect_values[] = {
    effect_values[0].text, effect_values[1].text, effect_values[2].text, effect_values[3].text,
    effect_values[4].text, effect_values[5].text, effect_values[6].text,
    effect_values[7].text, effect_values[8].text, effect_values[9].text, effect_values[10].text,
};
/* A group summary has no single dial-adjustable setting. Its individual
 * effects can be assigned independently. */
static void keep_effects(unsigned int index) { (void)index; }
XPP_MENU_ENTRY(film_effects_quick, .title = "FILM EFFECT",
    .count = sizeof quick_effect_values / sizeof quick_effect_values[0],
    .values = quick_effect_values, .get = active_effects, .set = keep_effects,
    .quick_summary_icon = FM_STOCK_ICON(film_effect), .quick_list_icon = FM_STOCK_ICON(film_effect),
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN);
#endif
#else
typedef int menu_order_film_effects_group_unused;
#endif
