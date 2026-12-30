/* X-T20 I.Q. policy: retain the stock rows in their native order, then group
 * installed mod rows. Weak references keep small selections free of empty
 * folders and disabled rows. SET-UP continues to use its native layout. */
#include "x70mod.h"
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#endif
#include "x70_menu.h"
#include "film_effects_group.h"

#if defined(XPP_MENU_LAYOUT) && defined(XPP_MENU_IQ_PAGES)
#define WEAK __attribute__((weak))
#define ROW(name) {.item = &(name)}
#define PAGE(name) {.page = &(name)}
#define TEXT(name, label) XPP_MENU_TEXT(xt20_text_##name, label)
#define PAGE_LAYOUT(name, rows, item, title) \
    static const struct xpp_menu_layout name = { \
        XPP_MENU_LAYOUT_PAGE, rows, sizeof rows / sizeof rows[0], item, title }

extern const struct xpp_menu_item shape_aspect_item WEAK, shape_item WEAK, aspect_ratio_editor_item WEAK, shape_jpeg_item WEAK;
extern const struct xpp_menu_item halation_item WEAK;
extern const struct xpp_menu_item halation_strength_item WEAK, halation_color_item WEAK, halation_size_item WEAK;
extern const struct xpp_menu_item mist_item WEAK, mist_type_item WEAK, mist_grade_item WEAK;
extern const struct xpp_menu_item light_leaks_item WEAK, light_leaks_level_item WEAK,
    light_leaks_color_item WEAK, light_leaks_expired_item WEAK, light_leaks_random_item WEAK;
extern const struct xpp_menu_item borders_item WEAK, borders_enabled_item WEAK, borders_style_item WEAK;
extern const struct xpp_menu_item negative_item WEAK;
extern const struct xpp_menu_item date_stamp_item WEAK, date_stamp_on_item WEAK,
    date_stamp_style_item WEAK, date_stamp_format_item WEAK, date_stamp_corner_item WEAK;
extern const struct xpp_menu_item color_chrome_effect_item WEAK, color_chrome_blue_item WEAK;
extern const struct xpp_menu_item monochromatic_warm_cool_item WEAK, monochromatic_magenta_green_item WEAK;
extern const struct xpp_menu_item film_editor_item WEAK, smooth_skin_item WEAK;
extern const struct xpp_menu_item effects_shuffle_item WEAK;
extern const struct xpp_menu_item tone_vignette_item WEAK, tone_rolloff_item WEAK;
extern const struct xpp_menu_item tone_shadow_item WEAK, tone_shadow_hue_item WEAK;
extern const struct xpp_menu_item tone_highlight_item WEAK, tone_highlight_hue_item WEAK, tone_balance_item WEAK;
#include "fm_a7_menu_projection.h"
#ifdef FM_A7_RECORD_clarity
extern const struct xpp_menu_item FM_A7_RECORD_clarity WEAK;
#define CLARITY_ROW ROW(FM_A7_RECORD_clarity)
#else
#define CLARITY_ROW {0}
#endif
extern const struct xpp_menu_item d_range_priority_item WEAK;
extern const struct xpp_menu_item tone_curve_item WEAK;
extern const struct xpp_menu_item recipes_list WEAK;
extern char recmenu_pixel_table[], recmenu_quality_table[], recmenu_rawcomp_table[], recmenu_fsim_table[];
extern char recmenu_grain_table[], recmenu_drange_table[], recmenu_wb_table[], recmenu_highlight_table[];
extern char recmenu_shadow_table[], recmenu_stillcolor_table[], recmenu_sharpness_table[], recmenu_nr_table[];
extern char recmenu_long_exposure_nr_table[], recmenu_leq_table[], recmenu_color_space_table[];
extern char recmenu_pixelmapping_table[], recmenu_select_custom_table[], recmenu_edit_custom_table[];
#define STOCK(table) {.stock = recmenu_##table##_table}

TEXT(shape, "SHAPE & ASPECT");
static const struct xpp_menu_layout_row shape_rows[] = {
    ROW(aspect_ratio_editor_item), ROW(shape_jpeg_item),
};
PAGE_LAYOUT(shape_page, shape_rows, &shape_item, &xt20_text_shape);

static const struct xpp_menu_layout_row halation_rows[] = { ROW(halation_strength_item), ROW(halation_color_item), ROW(halation_size_item) };
PAGE_LAYOUT(halation_page, halation_rows, &halation_item, 0);
static const struct xpp_menu_layout_row mist_rows[] = { ROW(mist_grade_item), ROW(mist_type_item) };
PAGE_LAYOUT(mist_page, mist_rows, &mist_item, 0);
static const struct xpp_menu_layout_row leaks_rows[] = {
    ROW(light_leaks_level_item), ROW(light_leaks_color_item), ROW(light_leaks_expired_item), ROW(light_leaks_random_item),
};
PAGE_LAYOUT(leaks_page, leaks_rows, &light_leaks_item, 0);
static const struct xpp_menu_layout_row borders_rows[] = {
    ROW(borders_enabled_item), ROW(borders_style_item), ROW(negative_item),
};
PAGE_LAYOUT(borders_page, borders_rows, &borders_item, 0);
static const struct xpp_menu_layout_row stamp_rows[] = {
    ROW(date_stamp_on_item), ROW(date_stamp_style_item), ROW(date_stamp_format_item), ROW(date_stamp_corner_item),
};
PAGE_LAYOUT(stamp_page, stamp_rows, &date_stamp_item, 0);

TEXT(split_toning, "SPLIT TONING");
static const struct xpp_menu_layout_row split_toning_rows[] = {
    ROW(tone_shadow_item), ROW(tone_shadow_hue_item), ROW(tone_highlight_item),
    ROW(tone_highlight_hue_item), ROW(tone_balance_item),
};
PAGE_LAYOUT(split_toning_page, split_toning_rows, 0, &xt20_text_split_toning);

static const struct xpp_menu_page film_effect_page = {.title = "FILM EFFECT"};
X70_MENU_ITEM(film_effects_item, PAGE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(film_effect),
#endif
    .key = 0x149, .label = "FILM EFFECT", .page = &film_effect_page,
    .value_resource_fn = FM_XppFilmEffects_summary,
};
static const struct xpp_menu_layout_row effects_rows[] = {
    ROW(effects_shuffle_item), PAGE(halation_page), PAGE(mist_page),
    PAGE(leaks_page), PAGE(borders_page), PAGE(stamp_page),
    ROW(tone_vignette_item), ROW(tone_rolloff_item), PAGE(split_toning_page),
};
PAGE_LAYOUT(effects_page, effects_rows, &film_effects_item, 0);

static const struct xpp_menu_layout_row image_rows[] = {
    STOCK(pixel), ROW(shape_aspect_item), STOCK(quality), STOCK(rawcomp), STOCK(fsim),
    ROW(monochromatic_warm_cool_item), ROW(monochromatic_magenta_green_item), ROW(film_editor_item),
    STOCK(grain),
    ROW(color_chrome_effect_item), ROW(color_chrome_blue_item),
    STOCK(drange), ROW(d_range_priority_item), STOCK(wb),
    STOCK(highlight), ROW(tone_curve_item), STOCK(shadow),
    STOCK(stillcolor), STOCK(sharpness), STOCK(nr), ROW(smooth_skin_item),
    CLARITY_ROW,
    STOCK(long_exposure_nr), STOCK(leq), STOCK(color_space), PAGE(effects_page), STOCK(pixelmapping),
    STOCK(select_custom), STOCK(edit_custom), ROW(recipes_list),
    PAGE(shape_page),
};

const struct xpp_menu_layout xpp_menu_layouts[] = {
    {XPP_MENU_SETUP_IMAGE, image_rows, sizeof image_rows / sizeof image_rows[0]},
};
const unsigned int xpp_menu_layout_count = sizeof xpp_menu_layouts / sizeof xpp_menu_layouts[0];
#else
typedef int menu_order_xt20_layout_unused;
#endif
