/* menu-order's card layout on the X100F 2.12 (lib/menu XPP_MENU_LAYOUT, x100f-212.h): every FujiMod row
 * of the X70 SD card build, in the X70 card's order, on the X100F's nearest stock lists. A row whose mod is on
 * the card takes its slot; a feature not on the card gets a disabled placeholder row with its X70 label
 * (no value, no popup, no setting behind it). Mod rows are named by their declarations, as weak
 * references, so a mod that is not linked leaves its slot to the placeholder. The tree, every deviation
 * from the X70 and what to check on the camera: the X100F port notes. Source of the X70 order:
 * the X70 SD card build / the X70 recipes branch (menu-order/order.c, lib/menu
 * declarations of the 43 card mods).
 */
#include "leica_x_menu.h"
#include "x70mod.h"
#include "x70_menu.h"

#ifdef XPP_MENU_LAYOUT
#ifdef XPP_MENU_IQ_PAGES
#include "fm_menu_declare.h"
#include "fm_a7_menu_projection.h"

FM_MENU(clarity_page, PAGE("CLARITY"));
FM_MENU_ATTACH(clarity_page, AFTER(shooting.sharpness), RECORD(clarity_page));
#endif
#define WEAK __attribute__((weak))

/* Mod rows: X70 declaration names (a port keeps them), and the X100F ports' own names. */
extern const struct xpp_menu_item recipes_list WEAK, recipes_lite_item WEAK;            /* recipes */
extern const struct xpp_menu_item film_effects_item WEAK;                               /* lib/film-effects */
extern const struct xpp_menu_item halation_strength_item WEAK, halation_color_item WEAK, halation_size_item WEAK;  /* halation (XPP rows) */
extern const struct xpp_menu_item light_leaks_level_item WEAK, light_leaks_color_item WEAK, light_leaks_expired_item WEAK;
extern const struct xpp_menu_item film_borders_item WEAK;                               /* film-borders (XPP row) */
extern const struct xpp_menu_item date_stamp_on_item WEAK, date_stamp_style_item WEAK, date_stamp_format_item WEAK,
    date_stamp_corner_item WEAK;                                                           /* date-stamp (XPP rows) */
extern const struct xpp_menu_item fujimod_page_item WEAK;                               /* lib/fujimod-page */
extern const struct xpp_menu_item film_editor_item WEAK, shape_item WEAK, snap_focus_distance_item WEAK;
extern const struct xpp_menu_item recipe_exif_item WEAK, zone_focus_item WEAK, film_icons_item WEAK;
extern const struct xpp_menu_item hud_layout_item WEAK, pixel_map_item WEAK, hide_films_item WEAK;
extern const struct xpp_menu_item shape_surround_item WEAK;                              /* surround-view */
extern const struct xpp_menu_item shape_guideline_item WEAK;                             /* framing-guideline */
extern const struct xpp_menu_item shape_aspect_item WEAK, aspect_ratio_editor_item WEAK;  /* aspect-ratio */
extern const struct xpp_menu_item d_range_priority_item WEAK;                           /* d-range-priority */
extern const struct xpp_menu_item color_chrome_item WEAK;                               /* color-chrome (X70 page) */
extern const struct xpp_menu_item color_chrome_effect_item WEAK, color_chrome_blue_item WEAK;   /* (XPP rows) */
extern const struct xpp_menu_item tone_curve_item WEAK, tone_curve_shadow_row WEAK;     /* tone-curve */
extern const struct xpp_menu_item clarity_item WEAK;                                    /* clarity */
extern const struct xpp_menu_item quick_start_item WEAK;                                /* lib/quick-start */
extern const struct xpp_menu_item quick_start_lamp_item WEAK;                           /* quick-start doze_lamp.c */
extern const struct xpp_menu_item menu_style_item WEAK;                                 /* menu-theme (lib/menu-setup) */
extern const struct xpp_menu_item dev_tools_item WEAK;                                  /* lib/dev-tools */
extern const struct xpp_menu_item opacity_menu_item WEAK, opacity_indicators_item WEAK; /* overlay-opacity */
extern const struct xpp_menu_item menu_animations_item WEAK;                            /* menu-animations */
extern const struct xpp_menu_item bindings_unlocked_heading WEAK;                       /* controls */
extern const struct xpp_menu_item bindings_row_exposure_compensation_dial WEAK, bindings_row_command_control WEAK;
extern const struct xpp_menu_item bindings_row_shutter_speed_dial WEAK, bindings_row_aperture_ring WEAK;
extern const struct xpp_menu_item bindings_row_focus_mode_selector WEAK, bindings_row_af_ae_lock_button WEAK;
extern const struct xpp_menu_item bindings_row_drive_button WEAK, bindings_row_quick_menu_button WEAK;
extern const struct xpp_menu_item bindings_row_command_control_press WEAK;
extern const struct xpp_menu_item date_folders_item WEAK, sd_volume_name_item WEAK;   /* date-folders, sd-volume-name */
extern const struct xpp_menu_item raw_crop_file_item WEAK;                              /* raw-crop-file */
extern const struct xpp_menu_entry date_folders_entry WEAK;

/* Placeholder texts: the X70 card's labels (MENU THEME is the card overlay's name for MENU STYLE). */
#define TEXT(name, label) XPP_MENU_TEXT(layout_text_##name, label)
TEXT(recipes, "RECIPES");               TEXT(film_effects, "FILM EFFECTS");     TEXT(fujimod, "FUJIMOD");
#ifdef XPP_MENU_SHORT_TITLES    /* x100f-212: the mod's own 15-character title (lib/menu-shooting/dynamic-range) */
#define DR_PRIORITY_TEXT "D RANGE PRIOR."
#else
#define DR_PRIORITY_TEXT "D RANGE PRIORITY"
#endif
TEXT(film_editor, "FILM EDITOR");       TEXT(shape, "SHAPE & ASPECT");          TEXT(snap, "MF SNAP FOCUS");
TEXT(recipe_exif, "RECIPE IN EXIF");    TEXT(zone, "ZONE FOCUS");               TEXT(film_icons, "FILM ICONS");
TEXT(hud, "HUD LAYOUT");                TEXT(dr_priority, DR_PRIORITY_TEXT);     TEXT(color_chrome, "COLOR CHROME");
TEXT(tone_curve, "TONE CURVE");         TEXT(clarity, "CLARITY");          TEXT(focus_scene, "FOCUS & SCENE");
TEXT(menu_theme, "MENU THEME");         TEXT(dev_tools, "FUJIMOD DEVTOOLS");
TEXT(menu_opacity, "MENU OPACITY");     TEXT(indicator_opacity, "INDICATOR OPACITY");
TEXT(animations, "MENU ANIMATIONS");    TEXT(unlocked, "UNLOCKED CONTROLS");
TEXT(ev_dial, "EV DIAL");               TEXT(command, "COMMAND CONTROL");       TEXT(shutter, "SHUTTER DIAL");
TEXT(aperture, "APERTURE RING");        TEXT(focus_mode, "FOCUS MODE");         TEXT(ael_afl, "AE-L/AF-L");
TEXT(drive, "DRIVE BUTTON");            TEXT(q_button, "Q BUTTON");             TEXT(command_press, "COMMAND PRESS");
TEXT(date_folders, "DATE FOLDERS");     TEXT(card_name, "FORMAT CARD NAME");

#define STOCK(table) {.stock = (table)}
#define ROW(name) {.item = &(name)}
#define ALT(name) {.item = &(name), .with_next = 1}
#define SLOT(name, text) {.item = &(name), .placeholder = &layout_text_##text}
/* A slot that shows nothing while its mod is not linked (no placeholder row). */
#define SLOT_QUIET(name) {.item = &(name)}
#define HEADING(text) {.placeholder = &layout_text_##text}

/* SHOOTING MENU (X70) -> the REC menu's I.Q. page. X70 order (menu-order/order.c): IMAGE SIZE, IMAGE
 * QUALITY, FILM SIMULATION, RECIPES, GRAIN EFFECT, FILM EFFECTS, FUJIMOD, ISO, WHITE BALANCE, DYNAMIC
 * RANGE, D RANGE PRIORITY, COLOR CHROME, TONE CURVE (HIGHLIGHT TONE's slot; SHADOW TONE hidden), COLOR,
 * SHARPNESS, CLARITY, NOISE REDUCTION, LONG EXPOSURE NR. The X70 FUJIMOD row opens a page; an I.Q. page
 * here is flat (lib/menu README "Pages"), so its rows follow a disabled FUJIMOD heading row. */
#ifdef XPP_MENU_IQ_PAGES
/* lib/menu XPP_MENU_IQ_PAGES: the X70's folders are real pages here (lib/menu README "Pages on the I.Q.
 * list"), nested as on the X70. A page layout orders a page's rows and moves the rows it names
 * onto the page; the page is the mod's own page item when that is on the card, else a page lib/menu makes
 * with the layout's title, and only when one of its rows (or a sub-page's) is on the card. A folder with no
 * ported row shows its gray placeholder in its slot, as the X70 shows one row at that level. A row naming a
 * page item (ROW(halation_item)) moves that page here with the rows its mod declares under it. */
#define PAGE(layout) {.page = &(layout)}
#define PAGE_SLOT(layout, text) {.page = &(layout), .placeholder = &layout_text_##text}
#define PAGE_LAYOUT(name, rows, item, text) \
    static const struct xpp_menu_layout name = { XPP_MENU_LAYOUT_PAGE, rows, sizeof rows / sizeof rows[0], item, text }

/* FUJIMOD > SHAPE & ASPECT (X70: lib/shape-state's page): ASPECT RATIO, EDIT ASPECT RATIOS (aspect-ratio
 * editor.c: a page of computed rows), SURROUND VIEW,
 * DESQUEEZE, DESQUEEZE JPEG (desqueeze, desqueeze-jpeg), DIGITAL FOCAL LENGTH (digital-focal-length/xpp; the
 * X70's is the renamed stock SHOOTING MENU row, whose caption this body cannot rename), then the X100F-only FRAMING GUIDE row
 * (framing-guideline; the X70's is an Fn chooser and SCREEN SET-UP values). */
TEXT(edit_ratios, "EDIT ASPECT RATIOS");    TEXT(desqueeze, "DESQUEEZE");      TEXT(desqueeze_jpeg, "DESQUEEZE JPEG");
extern const struct xpp_menu_item shape_desqueeze_item WEAK, shape_jpeg_item WEAK;   /* desqueeze, desqueeze-jpeg */
extern const struct xpp_menu_item digital_focal_length_item WEAK;                     /* digital-focal-length */
TEXT(focal_length, "DIGITAL FOCAL LENGTH");
static const struct xpp_menu_layout_row shape_page_rows[] = {
    ROW(shape_aspect_item),
    SLOT(aspect_ratio_editor_item, edit_ratios),
    ROW(shape_surround_item),
    SLOT(shape_desqueeze_item, desqueeze),
    SLOT(shape_jpeg_item, desqueeze_jpeg),
    SLOT(digital_focal_length_item, focal_length),
    ROW(shape_guideline_item),
};
PAGE_LAYOUT(shape_page, shape_page_rows, &shape_item, &layout_text_shape);

/* FUJIMOD (X70: lib/fujimod-page, rows by key): FILM EDITOR 1, SHAPE & ASPECT 2, RECIPE IN EXIF 4, FILM ICONS 7,
 * HUD LAYOUT 8, ZONE FOCUS 9, PIXEL MAPPING 9 (the X100F's is a stock I.Q. row with its
 * own dialog and stays on the I.Q. list: the X70 menu tree), HIDE FILMS 0x1a3 (hide-films' page, moved here from
 * SAVE DATA SET-UP as on the X70). ZONE FOCUS is the X-T20 ports' row, placed after
 * HUD LAYOUT as on the X70 card. */
static const struct xpp_menu_layout_row fujimod_page_rows[] = {
    SLOT(film_editor_item, film_editor),
    PAGE(shape_page),
    SLOT(recipe_exif_item, recipe_exif),
    SLOT(film_icons_item, film_icons),
    SLOT(hud_layout_item, hud),
    ROW(zone_focus_item),
    ROW(pixel_map_item),
    ROW(hide_films_item),
};
PAGE_LAYOUT(fujimod_page, fujimod_page_rows, &fujimod_page_item, &layout_text_fujimod);

/* FILM EFFECTS (X70: lib/film-effects' page, keys 0..5): DISPOSABLE, HALATION > STRENGTH,
 * COLOR; MIST FILTER > TYPE, GRADE (halation's mod, after HALATION as on the X70); LIGHT LEAKS > LEAKS, COLOR, EXPIRED, RANDOM; FILM BORDERS > BORDERS, STYLE; NEGATIVE; DATE STAMP > STAMP,
 * STYLE, FORMAT, CORNER. The X70 page items (halation_item ...) when a port keeps them, else the Epic 2 XPP rows
 * (x100f-epic12* declares them on the I.Q. list) on pages lib/menu makes with the X70 titles. All weak. */
TEXT(halation, "HALATION"); TEXT(mist, "MIST FILTER");
TEXT(light_leaks, "LIGHT LEAKS");
TEXT(borders, "FILM BORDERS"); TEXT(negative, "NEGATIVE"); TEXT(date_stamp, "DATE STAMP");
extern const struct xpp_menu_item disposable_item WEAK, halation_item WEAK, mist_item WEAK, light_leaks_item WEAK;
extern const struct xpp_menu_item borders_item WEAK, negative_item WEAK, date_stamp_item WEAK;
extern const struct xpp_menu_item halation_strength_item WEAK, halation_color_item WEAK, halation_size_item WEAK;
extern const struct xpp_menu_item mist_type_item WEAK, mist_grade_item WEAK;
extern const struct xpp_menu_item light_leaks_level_item WEAK, light_leaks_color_item WEAK, light_leaks_expired_item WEAK,
    light_leaks_random_item WEAK;
extern const struct xpp_menu_item effects_shuffle_item WEAK;
extern const struct xpp_menu_item borders_enabled_item WEAK, borders_style_item WEAK, film_borders_item WEAK;
extern const struct xpp_menu_item date_stamp_on_item WEAK, date_stamp_style_item WEAK, date_stamp_format_item WEAK,
    date_stamp_corner_item WEAK;
/* tone-effects/xpp: VIGNETTE, HIGHLIGHT ROLLOFF, SPLIT TONING's rows (X70 FILM EFFECTS keys 8, 9, 10). */
extern const struct xpp_menu_item tone_vignette_item WEAK, tone_rolloff_item WEAK, tone_shadow_item WEAK,
    tone_shadow_hue_item WEAK, tone_highlight_item WEAK, tone_highlight_hue_item WEAK, tone_balance_item WEAK;
/* MONOCHROMATIC COLOR's FILM EFFECTS row (dynamic build): shown on a monochrome film only. */
extern int tone_mono_visible(void) WEAK;
extern char *tone_mono_value(void) WEAK;
extern int tone_mono_open(void) WEAK;
#ifndef XPP_MENU_ORDER_DYNAMIC_EFFECTS
static const struct xpp_menu_layout_row halation_rows[] = { ROW(halation_strength_item), ROW(halation_color_item),
                                                           ROW(halation_size_item) };
PAGE_LAYOUT(halation_page, halation_rows, &halation_item, &layout_text_halation);
static const struct xpp_menu_layout_row mist_rows[] = { ROW(mist_type_item), ROW(mist_grade_item) };
PAGE_LAYOUT(mist_page, mist_rows, &mist_item, &layout_text_mist);
static const struct xpp_menu_layout_row light_leaks_rows[] = {
    ROW(light_leaks_level_item), ROW(light_leaks_color_item), ROW(light_leaks_expired_item), ROW(light_leaks_random_item),
};
PAGE_LAYOUT(light_leaks_page, light_leaks_rows, &light_leaks_item, &layout_text_light_leaks);
static const struct xpp_menu_layout_row borders_rows[] = {
    ROW(borders_enabled_item), ROW(borders_style_item), ROW(film_borders_item),
};
PAGE_LAYOUT(borders_page, borders_rows, &borders_item, &layout_text_borders);
static const struct xpp_menu_layout_row date_stamp_rows[] = {
    ROW(date_stamp_on_item), ROW(date_stamp_style_item), ROW(date_stamp_format_item), ROW(date_stamp_corner_item),
};
PAGE_LAYOUT(date_stamp_page, date_stamp_rows, &date_stamp_item, &layout_text_date_stamp);
static const struct xpp_menu_layout_row film_effects_page_rows[] = {
    ROW(disposable_item),
    PAGE(halation_page),
    PAGE(mist_page),
    PAGE(light_leaks_page),
    PAGE(borders_page),
    ROW(negative_item),
    PAGE(date_stamp_page),
};
PAGE_LAYOUT(film_effects_page, film_effects_page_rows, &film_effects_item, &layout_text_film_effects);
#else
/* FILM EFFECTS as lib/menu dynamic pages (target switch XPP_MENU_ORDER_DYNAMIC_EFFECTS, x100f-entries): the same tree,
 * labels, titles and order as the page layouts above (HALATION > STRENGTH, COLOR; MIST FILTER > TYPE, GRADE; LIGHT LEAKS >
 * LEAKS, COLOR, EXPIRED, RANDOM; FILM BORDERS > BORDERS, STYLE; NEGATIVE; DATE STAMP > STAMP, STYLE, FORMAT, CORNER; then
 * tone-effects' VIGNETTE, HIGHLIGHT ROLLOFF and SPLIT TONING > SHADOWS, SHADOW HUE, HIGHLIGHTS, HIGHLIGHT HUE, BALANCE), but
 * its value rows are dynamic item rows (xpp_menu_dynamic .item): each keeps its item's stock value popup and its mod's
 * apply, and none takes an XPP_MENU_ENTRIES_MAX entry or a page slot (camera test S declared 50 of 50). A sub-page or row whose
 * mod is not linked is left out, as the layout leaves an empty page out. The page opens from menu_order_film_effects_item,
 * the I.Q. list's FILM EFFECTS row. */
#ifndef XPP_MENU_DYNAMIC
#error "XPP_MENU_ORDER_DYNAMIC_EFFECTS needs lib/menu's XPP_MENU_DYNAMIC"
#endif
extern struct xpp_menu_list ui_shooting_menu_node;   /* lib/menu-shooting: the I.Q. list */
enum { FE_SUB_ROWS = 5, P_FE = 0, P_HALATION, P_MIST, P_LEAKS, P_BORDERS, P_STAMP, P_SPLIT, FE_PAGES, P_MONO_ROW = FE_PAGES };
struct fe_entry {
    const char *label;
    unsigned int page;                          /* its sub-page (P_*), or P_FE for an item row on FILM EFFECTS */
    const struct xpp_menu_item *rows[FE_SUB_ROWS];   /* weak: 0 when the mod is not linked */
};
static const struct fe_entry fe_entries[] = {
    {"RANDOM EFFECTS", P_FE, {&effects_shuffle_item}},      /* effects-shuffle/xpp: first */
    {"HALATION", P_HALATION, {&halation_strength_item, &halation_color_item, &halation_size_item}},
    {"MIST FILTER", P_MIST, {&mist_type_item, &mist_grade_item}},
    {"LIGHT LEAKS", P_LEAKS, {&light_leaks_level_item, &light_leaks_color_item, &light_leaks_expired_item,
                               &light_leaks_random_item}},
    {"FILM BORDERS", P_BORDERS, {&borders_enabled_item, &borders_style_item, &film_borders_item}},
    {"NEGATIVE", P_FE, {&negative_item}},
    {"DATE STAMP", P_STAMP, {&date_stamp_on_item, &date_stamp_style_item, &date_stamp_format_item, &date_stamp_corner_item}},
    /* tone-effects (the X70 page's last rows, keys 8, 9, 10) */
    {"VIGNETTE", P_FE, {&tone_vignette_item}},
    {"HIGHLIGHT ROLLOFF", P_FE, {&tone_rolloff_item}},
    {"SPLIT TONING", P_SPLIT, {&tone_shadow_item, &tone_shadow_hue_item, &tone_highlight_item, &tone_highlight_hue_item,
                               &tone_balance_item}},
    {"MONOCHROMATIC COLOR", P_MONO_ROW, {0}},   /* tone-effects (was an I.Q. row): after SPLIT TONING, monochrome films only */
};
enum { FE_ENTRIES = sizeof fe_entries / sizeof fe_entries[0] };
/* Entry k's row-th linked item, or 0. */
static const struct xpp_menu_item *fe_item(unsigned int k, unsigned int row)
{
    unsigned int i;
    for (i = 0; k < FE_ENTRIES && i < FE_SUB_ROWS; ++i)
        if (fe_entries[k].rows[i] && !row--) return fe_entries[k].rows[i];
    return 0;
}
/* Entry k is on the card. */
static int fe_present(unsigned int k)
{
    if (fe_entries[k].page == P_MONO_ROW) return tone_mono_visible && tone_mono_visible();
    return fe_item(k, 0) != 0;
}
/* FILM EFFECTS' row-th row: the entry it shows (FE_ENTRIES: none). */
static unsigned int fe_entry_of(unsigned int row)
{
    unsigned int k;
    for (k = 0; k < FE_ENTRIES; ++k)
        if (fe_present(k) && !row--) return k;
    return FE_ENTRIES;
}
static unsigned int fe_page(unsigned int p) { return xpp_menu_dynamic_fifth_base() + p; }
static unsigned int fe_count(void)
{
    unsigned int n = 0;
    while (fe_entry_of(n) < FE_ENTRIES) ++n;
    return n;
}
static const char *fe_label(unsigned int row)
{
    unsigned int k = fe_entry_of(row);
    return k < FE_ENTRIES ? fe_entries[k].label : 0;
}
/* A sub-page's row: a blank one-row value, so its child has a row as an engine page row's child has (stock draws the
 * sub-list mark on the cursor row) and nothing shows in the value column. */
static const char *fe_value(unsigned int row)
{
    unsigned int k = fe_entry_of(row);
    if (k < FE_ENTRIES && fe_entries[k].page == P_MONO_ROW) return tone_mono_value();
    return k < FE_ENTRIES ? " " : 0;
}
static const struct xpp_menu_item *fe_row_item(unsigned int row)
{
    unsigned int k = fe_entry_of(row);
    return k < FE_ENTRIES && fe_entries[k].page == P_FE ? fe_item(k, 0) : 0;
}
static const char *fe_title(void) { return "FILM EFFECTS"; }
static int fe_activate(unsigned int row, unsigned int key)
{
    unsigned int k = fe_entry_of(row);
    if (key == 4 || key == 9) return XPP_MENU_DYN_UP;              /* LEFT, DISP/BACK: up, as on an engine page */
    if (k >= FE_ENTRIES || fe_entries[k].page == P_FE) return XPP_MENU_DYN_CONSUME;
    if (fe_entries[k].page == P_MONO_ROW) return tone_mono_open();
    return XPP_MENU_DYN_OPEN(fe_page(fe_entries[k].page));
}
static const struct xpp_menu_dynamic fe_root = {
    .capacity = FE_ENTRIES, .keys = 1u << 4 | 1u << 9, .count = fe_count, .label = fe_label, .value = fe_value,
    .title = fe_title,
    .activate = fe_activate, .item = fe_row_item,
};
/* A sub-page: entry K's linked items, titled with its label. */
static unsigned int fe_sub_count(unsigned int k)
{
    unsigned int n = 0;
    while (fe_item(k, n)) ++n;
    return n;
}
static int fe_sub_activate(unsigned int row, unsigned int key)
{
    (void)row;
    return key == 4 || key == 9 ? XPP_MENU_DYN_UP : XPP_MENU_DYN_CONSUME;
}
#define FE_SUB(name, k, rows) \
    static unsigned int name##_count(void) { return fe_sub_count(k); } \
    static const char *name##_title(void) { return fe_entries[k].label; } \
    static const struct xpp_menu_item *name##_item(unsigned int row) { return fe_item(k, row); } \
    static const struct xpp_menu_dynamic name = { \
        .capacity = rows, .keys = 1u << 4 | 1u << 9, .count = name##_count, .title = name##_title, \
        .activate = fe_sub_activate, .item = name##_item, }
FE_SUB(fe_halation, 1, 2);
FE_SUB(fe_mist, 2, 2);
FE_SUB(fe_leaks, 3, 4);
FE_SUB(fe_borders, 4, 3);
FE_SUB(fe_stamp, 6, 4);
FE_SUB(fe_split, 9, 5);
const struct xpp_menu_dynamic *const xpp_menu_dynamic_fifth_pages[FE_PAGES] = {
    [P_FE] = &fe_root, [P_HALATION] = &fe_halation, [P_MIST] = &fe_mist, [P_LEAKS] = &fe_leaks,
    [P_BORDERS] = &fe_borders, [P_STAMP] = &fe_stamp, [P_SPLIT] = &fe_split,
};
const unsigned int xpp_menu_dynamic_fifth_page_count = FE_PAGES;
static int fe_open(const struct xpp_menu_item *item, int event)
{
    (void)item; (void)event;
    return XPP_MENU_DYN_OPEN(fe_page(P_FE));
}
/* The I.Q. list's FILM EFFECTS row: MENU/OK or RIGHT opens the page. A menu-only value row with one blank choice (as
 * recipes' RECIPES row), so its child has a row as the page row's had (stock draws the sub-list mark on the cursor row),
 * nothing shows in the value column, and it has no Fn or Q row. */
static unsigned int fe_open_count(const struct xpp_menu_item *item) { (void)item; return 1; }
static const char *fe_open_label(const struct xpp_menu_item *item, unsigned int index) { (void)item; (void)index; return " "; }
static int fe_open_current(const struct xpp_menu_item *item) { (void)item; return 0; }
static void fe_open_apply(const struct xpp_menu_item *item, unsigned int index) { (void)item; (void)index; }
static const struct xpp_menu_choices fe_open_choices = { fe_open_count, fe_open_label, fe_open_current, fe_open_apply, 0 };
X70_MENU_ITEM(menu_order_film_effects_item, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = 0x150, .label = "FILM EFFECTS", .activate = fe_open,
    .dynamic_choices = &fe_open_choices, .choice_capacity = 1, .menu_only = 1,
};
#endif

TEXT(sim_wb, LEICA_X_HEADING_WB);     /* COLOR CHROME page heading: film-sims blanks it unless LEICA X is selected */

/* COLOR CHROME (X70: color-chrome's page, COLOR CHROME EFFECT and COLOR CHROME FX BLUE): the XPP port's two rows
 * (their own 15-character titles, COLOR CHROME and CHROME FX BLUE), on a page lib/menu makes unless the X70 page
 * item is linked. */
static const struct xpp_menu_layout_row color_chrome_page_rows[] = {
    ROW(color_chrome_effect_item), ROW(color_chrome_blue_item),
    HEADING(sim_wb),            /* the WB shift LEICA X bakes in (no WB SHIFT row on this body); COLOR and HIGHLIGHT show on their own rows */
};
PAGE_LAYOUT(color_chrome_page, color_chrome_page_rows, &color_chrome_item, &layout_text_color_chrome);

/* CLARITY (X70: clarity's page: CLARITY, STRENGTH). */
#ifdef FM_A7_RECORD_clarity_state
extern const struct xpp_menu_item FM_A7_RECORD_clarity_state WEAK, FM_A7_RECORD_clarity_strength WEAK;
static const struct xpp_menu_layout_row clarity_rows[] = {
    ROW(FM_A7_RECORD_clarity_state), ROW(FM_A7_RECORD_clarity_strength),
};
#else
static const struct xpp_menu_layout_row clarity_rows[] = { {0}, {0} };
#endif
PAGE_LAYOUT(clarity_page, clarity_rows, &clarity_item, &layout_text_clarity);

/* FOCUS & SCENE (X70 card the X70 SD card build, menu-order/ae_af_lock.c): ZONE FOCUS > ZONE READOUT,
 * SHOW IN AF, CIRCLE OF CONFUSION, UNITS (+ SET HYPERFOCAL: the X70's Fn action is a row here, zone-focus/xpp);
 * MF SNAP FOCUS, a value row (the X70 card's direct OFF / distances / INF / HYPERFOCAL popup, snap-focus);
 * then the stock AE/AF-LOCK MODE, AE/AF-LOCK BUTTON and SCENE POSITION rows, which stay in the X100F's AF/MF
 * tab (no SCENE POSITION here). */
extern const struct xpp_menu_item zone_readout_item WEAK, zone_in_af_item WEAK, zone_coc_item WEAK, zone_units_item WEAK;
extern const struct xpp_menu_item zone_hyperfocal_item WEAK;
static const struct xpp_menu_layout_row zone_rows[] = {
    ROW(zone_readout_item), ROW(zone_in_af_item), ROW(zone_coc_item), ROW(zone_units_item),
    ROW(zone_hyperfocal_item),
};
PAGE_LAYOUT(zone_page, zone_rows, &zone_focus_item, &layout_text_zone);
/* FOCUS PEAKING (X70 focus-peaking: FOCUS & SCENE row 6, after ZONE FOCUS and MF SNAP FOCUS; its page PEAKING STYLE,
 * COLORS, B&W VIEW): the XPP port's rows (focus-peaking/xpp) on a page lib/menu makes with this title; no row without
 * the mod. With XPP_MENU_AFMF the FOCUS & SCENE page (and so FOCUS PEAKING) is on the AF/MF tab, above the stock
 * MF ASSIST row. */
TEXT(peaking, "FOCUS PEAKING");
extern const struct xpp_menu_item peaking_style_item WEAK, peaking_colors_item WEAK, peaking_bw_item WEAK;
static const struct xpp_menu_layout_row peaking_rows[] = {
    ROW(peaking_style_item), ROW(peaking_colors_item), ROW(peaking_bw_item),
};
PAGE_LAYOUT(peaking_page, peaking_rows, 0, &layout_text_peaking);
static const struct xpp_menu_layout_row focus_page_rows[] = {
    PAGE_SLOT(zone_page, zone),
    SLOT(snap_focus_distance_item, snap),
    PAGE(peaking_page),
};
PAGE_LAYOUT(focus_page, focus_page_rows, 0, &layout_text_focus_scene);

/* SET-UP > FUJIMOD DEVTOOLS (X70 lib/dev-tools' page; the X70 SD card build: OVERLAY RENDERING; USB DEBUGGING, AF SCENE
 * CAPTURE and BUG REPORT SHORTCUT are not on his card, BUILD OVERLAY was deleted from main on 11-09). */
extern const struct xpp_menu_item screen_overlay_rendering_item WEAK;
static const struct xpp_menu_layout_row dev_tools_rows[] = { ROW(screen_overlay_rendering_item) };
PAGE_LAYOUT(dev_tools_page, dev_tools_rows, &dev_tools_item, &layout_text_dev_tools);

/* SHOOTING MENU (X70) -> the REC menu's I.Q. page, with the X70's pages. */
static const struct xpp_menu_layout_row image_rows[] = {
    STOCK(recmenu_pixel_table),             /* IMAGE SIZE (stays first: the boot table walk reads row 0) */
    STOCK(recmenu_quality_table),           /* IMAGE QUALITY (jpeg-max's values when on the card) */
    STOCK(recmenu_rawcomp_table),           /* RAW RECORDING (X100F only; the X100VI's place) */
    STOCK(recmenu_fsim_table),              /* FILM SIMULATION (film-sims' films) */
    ALT(recipes_list), SLOT(recipes_lite_item, recipes),    /* RECIPES: recipes' own page */
    STOCK(recmenu_grain_table),             /* GRAIN EFFECT: the camera's own, in film-grain's X70 slot */
#ifdef XPP_MENU_ORDER_DYNAMIC_EFFECTS
    SLOT(menu_order_film_effects_item, film_effects),   /* FILM EFFECTS: the dynamic pages above (x100f-entries) */
#else
    PAGE_SLOT(film_effects_page, film_effects),
#endif
    PAGE_SLOT(fujimod_page, fujimod),       /* screen 1 ends here, as the X70's (x100f-ui) */
    STOCK(recmenu_wb_table),                /* WHITE BALANCE (ISO: no I.Q. row on the X100F) */
    STOCK(recmenu_drange_table),            /* DYNAMIC RANGE */
    SLOT(d_range_priority_item, dr_priority),
    PAGE_SLOT(color_chrome_page, color_chrome),
    SLOT(tone_curve_item, tone_curve),      /* X70: replaces HIGHLIGHT TONE and hides SHADOW TONE (tone-curve/xpp) */
    STOCK(recmenu_highlight_table),         /* HIGHLIGHT TONE (tone-curve/xpp's row rule hides it when on the card) */
    ROW(tone_curve_shadow_row),             /* the X70's Q-tile row; the X100F port has none */
    STOCK(recmenu_shadow_table),            /* SHADOW TONE (hidden with HIGHLIGHT TONE) */
    STOCK(recmenu_stillcolor_table),        /* COLOR */
    STOCK(FM_A7_STOCK_CHILD_clarity_page), /* SHARPNESS */
    ALT(clarity_item),                      /* CLARITY: the XPP port's one row (OFF, -5..+5) in the folder's slot, */
    PAGE_SLOT(clarity_page, clarity),       /* else the X70's CLARITY > CLARITY, STRENGTH */
    STOCK(recmenu_nr_table),                /* NOISE REDUCTION (noise-reduction's values) */
    STOCK(setup_r_noise_dec_table),         /* LONG EXPOSURE NR */
#ifndef XPP_MENU_AFMF
    PAGE_SLOT(focus_page, focus_scene),     /* FOCUS & SCENE (with XPP_MENU_AFMF: on the AF/MF tab, below) */
#endif
    STOCK(recmenu_color_space_table),       /* COLOR SPACE (X100F only) */
    /* The X100VI's last I.Q. rows (the X100VI): PIXEL MAPPING
     * (stock here; X70: on FUJIMOD), then the custom settings (X70: RECIPES takes SELECT's row and hides
     * EDIT/SAVE; this card's recipes keeps both, so they move out of screen 1). */
    STOCK(recmenu_pixelmapping_table),      /* PIXEL MAPPING */
    STOCK(custom_set_call_table),           /* SELECT CUSTOM SETTING */
    STOCK(custom_set_save_table),           /* EDIT/SAVE CUSTOM SETTING */
};
#else
static const struct xpp_menu_layout_row image_rows[] = {
    STOCK(recmenu_pixel_table),             /* IMAGE SIZE (stays first: the boot table walk reads row 0) */
    STOCK(recmenu_quality_table),           /* IMAGE QUALITY (jpeg-max's values when on the card) */
    STOCK(recmenu_rawcomp_table),           /* RAW RECORDING (X100F only; the X100VI's place) */
    STOCK(recmenu_fsim_table),              /* FILM SIMULATION (film-sims' films) */
    ALT(recipes_list), SLOT(recipes_lite_item, recipes),
    STOCK(custom_set_call_table),           /* SELECT CUSTOM SETTING (X70: RECIPES takes its row) */
    STOCK(custom_set_save_table),           /* EDIT/SAVE CUSTOM SETTING (X70: hidden by recipes) */
    STOCK(recmenu_grain_table),             /* GRAIN EFFECT: the camera's own, in film-grain's X70 slot */
    /* FILM EFFECTS: the X70 page (FILM MODE, HALATION, LIGHT LEAKS, FILM BORDERS, NEGATIVE, DATE STAMP), or the XPP
     * rows of the effects on the card (flat: an I.Q. page opens no page here) */
    ALT(halation_strength_item), ALT(halation_color_item), ALT(halation_size_item), ALT(mist_type_item), ALT(mist_grade_item),
    ALT(light_leaks_level_item), ALT(light_leaks_color_item), ALT(light_leaks_expired_item), ALT(film_borders_item),
    ALT(date_stamp_on_item), ALT(date_stamp_style_item), ALT(date_stamp_format_item), ALT(date_stamp_corner_item),
    SLOT(film_effects_item, film_effects),
    HEADING(fujimod),                       /* FUJIMOD page (flat here) */
    SLOT(film_editor_item, film_editor),
    ALT(shape_aspect_item), ALT(shape_surround_item), SLOT(shape_item, shape),
    SLOT(recipe_exif_item, recipe_exif),
    SLOT(film_icons_item, film_icons),
    SLOT(hud_layout_item, hud),
    ALT(pixel_map_item), STOCK(recmenu_pixelmapping_table),   /* PIXEL MAPPING: native here, in the X70 slot */
    ROW(hide_films_item),                   /* X100F port: SAVE DATA SET-UP page (not this list) */
    ROW(fujimod_page_item),                 /* any other FUJIMOD row: end of the group */
    STOCK(recmenu_wb_table),                /* WHITE BALANCE (ISO: no I.Q. row on the X100F) */
    STOCK(recmenu_drange_table),            /* DYNAMIC RANGE */
    SLOT(d_range_priority_item, dr_priority),
    ALT(color_chrome_item), ALT(color_chrome_effect_item), SLOT(color_chrome_blue_item, color_chrome),
    SLOT(tone_curve_item, tone_curve),      /* X70: replaces HIGHLIGHT TONE and hides SHADOW TONE (tone-curve/xpp) */
    STOCK(recmenu_highlight_table),         /* HIGHLIGHT TONE (tone-curve/xpp's row rule hides it when on the card) */
    ROW(tone_curve_shadow_row),             /* the X70's Q-tile row; the X100F port has none */
    STOCK(recmenu_shadow_table),            /* SHADOW TONE (hidden with HIGHLIGHT TONE) */
    STOCK(recmenu_stillcolor_table),        /* COLOR */
    STOCK(recmenu_sharpness_table),         /* SHARPNESS */
    SLOT(clarity_item, clarity),
    STOCK(recmenu_nr_table),                /* NOISE REDUCTION (noise-reduction's values) */
    STOCK(setup_r_noise_dec_table),         /* LONG EXPOSURE NR */
    HEADING(focus_scene),                   /* X70 FOCUS & SCENE page (flat here): its card rows */
    SLOT(zone_focus_item, zone),            /* ZONE FOCUS (X70: a nested page) */
    SLOT(snap_focus_distance_item, snap),             /* MF SNAP FOCUS; the page's stock AE/AF-LOCK rows stay in AF/MF here */
    STOCK(recmenu_color_space_table),       /* COLOR SPACE (X100F only) */
};
#endif

#if defined(XPP_MENU_IQ_PAGES) && defined(XPP_MENU_AFMF)
/* AF/MF tab (lib/menu XPP_MENU_AFMF, x100f-afmf). The X70 has one SHOOTING MENU; its AF/MF block (menu-order/order.c,
 * the X70 SD card build) is FOCUS & SCENE (the page "opens ahead of AUTOFOCUS SETTING"), AUTOFOCUS SETTING,
 * AF RANGE, AF MISS (the af mod, 0x147/0x148 after 0x8d), MF ASSIST, INTERLOCK SPOT AE & FOCUS AREA. The X100F keeps
 * those rows on its own AF/MF tab, the autofocus rows inline (no AUTOFOCUS SETTING folder): FOCUS & SCENE first, then
 * the autofocus rows FOCUS AREA .. AF+MF (emulator, re/afmf), then AF RANGE and AF MISS (gray: the af mod is not ported, lib/menu
 * README), then MF ASSIST and the rest in stock order. Stock rows by child table (x100f-212.h XPP_AFMF_STOCK_ROW_LIST). */
#define AFMF_STOCK(table) {.stock = (const void *)(table)}
extern const struct xpp_menu_item af_range_item WEAK, af_miss_item WEAK;   /* af (X70 names) */
TEXT(af_range, "AF RANGE");             TEXT(af_miss, "AF MISS");
static const struct xpp_menu_layout_row afmf_rows[] = {
    PAGE_SLOT(focus_page, focus_scene),     /* FOCUS & SCENE > ZONE FOCUS >, MF SNAP FOCUS */
    AFMF_STOCK(0xe5f5f0u),       /* FOCUS AREA */
    AFMF_STOCK(0xe90ee0u),       /* AF MODE */
    AFMF_STOCK(0xe9e5f0u),       /* AF POINT DISPLAY */
    AFMF_STOCK(0xe9408cu),       /* NUMBER OF FOCUS POINTS */
    AFMF_STOCK(0xe808e0u),       /* PRE-AF */
    AFMF_STOCK(0xe9a0ecu),       /* AF ILLUMINATOR */
    AFMF_STOCK(0xe973f4u),       /* FACE/EYE DETECTION SETTING */
    AFMF_STOCK(0xe605c0u),       /* AF+MF */
    SLOT(af_range_item, af_range),          /* AF RANGE: FULL / 0.3 M - INF / 1 M - INF */
    SLOT(af_miss_item, af_miss),            /* AF MISS: HOLD / HYPERFOCAL */
    STOCK(XPP_MENU_LAYOUT_STOCK),           /* MF ASSIST, FOCUS CHECK, INTERLOCK SPOT AE & FOCUS AREA, INSTANT AF
                                             * SETTING, DEPTH-OF-FIELD SCALE, RELEASE/FOCUS PRIORITY, CORRECTED AF FRAME */
};
#endif

/* SET-UP root (X70: MENU THEME 0x110 and FUJIMOD DEVTOOLS 0x170 after the stock rows). POWER
 * MANAGEMENT's own list is a property-0x49 value list, not a menu-item list, so QUICK START (X70: POWER
 * MANAGEMENT 0x110) sits right after that section's row. */
static const struct xpp_menu_layout_row setup_rows[] = {
    STOCK(setup_base_table), STOCK(setup_sound_table), STOCK(setup_show_table), STOCK(setup_button_table),
    STOCK(setup_power_table),               /* POWER MANAGEMENT */
    SLOT_QUIET(quick_start_item),           /* no placeholder: the row is absent when quick-start is not in the build */
    SLOT_QUIET(quick_start_lamp_item),      /* DOZE LAMP, right under QUICK START */
    STOCK(setup_save_table), STOCK(setup_connect_setting_table),
    SLOT(menu_style_item, menu_theme),
#ifdef XPP_MENU_IQ_PAGES
    PAGE_SLOT(dev_tools_page, dev_tools),   /* FUJIMOD DEVTOOLS > OVERLAY RENDERING */
#else
    SLOT(dev_tools_item, dev_tools),        /* BUILD OVERLAY, OVERLAY RENDERING */
#endif
};

/* SCREEN SET-UP (X70: MENU OPACITY 0x110, INDICATOR OPACITY 0x111, MENU ANIMATIONS 0x112 after stock). */
static const struct xpp_menu_layout_row screen_rows[] = {
    STOCK(XPP_MENU_LAYOUT_STOCK),
    SLOT(opacity_menu_item, menu_opacity),
    SLOT(opacity_indicators_item, indicator_opacity),
    SLOT(menu_animations_item, animations),
};

/* BUTTON/DIAL SETTING (X70: the UNLOCKED CONTROLS heading and one row per control after stock; the X70's
 * AUTO LEVER row has no X100F control and is left out). */
static const struct xpp_menu_layout_row button_rows[] = {
    STOCK(XPP_MENU_LAYOUT_STOCK),
    SLOT(bindings_unlocked_heading, unlocked),
    SLOT(bindings_row_exposure_compensation_dial, ev_dial),
    SLOT(bindings_row_command_control, command),
    SLOT(bindings_row_shutter_speed_dial, shutter),
    SLOT(bindings_row_aperture_ring, aperture),
    SLOT(bindings_row_focus_mode_selector, focus_mode),
    SLOT(bindings_row_af_ae_lock_button, ael_afl),
    SLOT(bindings_row_drive_button, drive),
    SLOT(bindings_row_quick_menu_button, q_button),
    SLOT(bindings_row_command_control_press, command_press),
};

/* SAVE DATA SET-UP (X70 SAVE DATA SETTING: DATE FOLDERS key 0, FORMAT CARD NAME key 1, RAW CROP FILE key 3 after
 * stock). */
static const struct xpp_menu_layout_row save_rows[] = {
    STOCK(XPP_MENU_LAYOUT_STOCK),
    ALT(date_folders_item), {.entry = &date_folders_entry, .placeholder = &layout_text_date_folders},
    SLOT(sd_volume_name_item, card_name),
    ROW(raw_crop_file_item),
};

#define LIST(id, rows) {id, rows, sizeof rows / sizeof rows[0]}
const struct xpp_menu_layout xpp_menu_layouts[] = {
    LIST(XPP_MENU_SETUP_IMAGE, image_rows),
    LIST(XPP_MENU_SETUP_ROOT, setup_rows),
    LIST(XPP_MENU_SETUP_SCREEN, screen_rows),
    LIST(XPP_MENU_SETUP_BUTTONS, button_rows),
    LIST(XPP_MENU_SETUP_SAVE_DATA, save_rows),
#if defined(XPP_MENU_IQ_PAGES) && defined(XPP_MENU_AFMF)
    LIST(XPP_MENU_SETUP_AFMF, afmf_rows),
#endif
};
const unsigned int xpp_menu_layout_count = sizeof xpp_menu_layouts / sizeof xpp_menu_layouts[0];
#else
typedef int menu_order_layout_unused;   /* no layout without lib/menu's XPP_MENU_LAYOUT (X-T20) */
#endif
