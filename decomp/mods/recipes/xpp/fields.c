/* RECIPES (XPP): the stock fields a recipe sets, read and written through stock's own menu
 * routines, exactly as a choice in the I.Q. menu is.
 *
 * Mechanism (X100F 2.12, read from the image; the X100F port notes "Evidence"):
 *   - setp_apply_row(setting, key) 0x14be8ec matches `key` against the ROW INDEX of the
 *     setting's conversion table setp_conv_tables[setting] (conv_lookup_body 0xbebe64 with
 *     from-column 0), then stores that row's columns. A menu row key is that row index.
 *   - setp_effective_get(setting) 0x14c47b0 answers the key the menu shows (the row whose
 *     stored column matches the stored value), or 0x7ffffffe when the setting is unavailable.
 *   - Conversion rows are {c0, c1, c2, c3} words ended by an all-0xffff row; c3 is the
 *     Fujifilm remote (PTP) code of the value: films (1 PROVIA, 2 VELVIA, 3 ASTIA, 4 PRO Neg.
 *     Hi, 5 PRO Neg. Std, 6..9 MONOCHROME/+Ye/+R/+G, 10 SEPIA, 11 CLASSIC CHROME, 12..15
 *     ACROS/+Ye/+R/+G; film-sims adds 16 ETERNA, 17 Classic Neg., 21 LEICA X), WB (2 AUTO, 4 daylight,
 *     6 incandescent, 8 underwater, 0x8001..3 fluorescent, 0x8006 shade, 0x8007 K,
 *     0x8008..a custom), DR (65535 AUTO, 100, 200, 400), tones in tenths, NR 0x0000..0x8000
 *     (+2 .. -4), grain (1 OFF, 2 WEAK, 3 STRONG), Kelvin in K, the WB shift -9..+9.
 * So a recipe value is a c3 code, and its key is found in the live table at apply time
 * (film-sims' extended film table included). A value is applied only when a row of the
 * menu the camera serves for that setting now offers its key.
 */
#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif
#include <string.h>
#include "x70mod.h"
#include "fm_hook.h"
#include "recipes_xpp.h"
#include "fm_recipe_codes.h"
#include "fm_recipe_names.h"
#ifdef XPP_RECIPES_EDITOR
#include "../../lib/focal-editor-json/include/editor_recipe_json.h"
#endif

#ifdef XPP_RECIPES_FULL
#if !defined(XPP_SETP_FILM_SIM) || !defined(XPP_SETP_WB) || !defined(XPP_SETP_WB_RED) || !defined(XPP_SETP_AUTO3_BASE)
#error "recipes/xpp: the target header names the setting codes (x100f-212.h)"
#endif

extern const unsigned int *const setp_conv_tables[];
/* Writable char arrays, as a target header that declares them has them (lib/menu rewrites their
 * rows); this file only reads them. */
extern char recmenu_fsim_table[], recmenu_drange_table[], recmenu_wb_table[];
extern char recmenu_highlight_table[], recmenu_shadow_table[], recmenu_stillcolor_table[];
extern char recmenu_sharpness_table[], recmenu_nr_table[], recmenu_grain_table[];
/* lib/menu's hooks on these two; their stock paths (FM_HOOK_ENTRY_ARGS) are stock's own routine. */
void setp_apply_row_hook_stock(void);
void setp_effective_get_hook_stock(void);
typedef unsigned int apply_fn(unsigned int, unsigned int);
typedef unsigned int get_fn(unsigned int);
/* color-chrome/xpp, when it is on the card. */

enum { ROW_END = 0x7ffffffe, CONV_ROWS_MAX = FM_RECIPE_ROWS };

static const unsigned short settings[RX_FIELDS] = {
    XPP_SETP_FILM_SIM, XPP_SETP_DRANGE, XPP_SETP_WB, XPP_SETP_KELVIN, XPP_SETP_WB_RED,
    XPP_SETP_WB_BLUE, XPP_SETP_HIGHLIGHT, XPP_SETP_SHADOW, XPP_SETP_COLOR, XPP_SETP_SHARPNESS,
    XPP_SETP_NR, XPP_SETP_GRAIN, XPP_SETP_AUTO3_BASE, XPP_SETP_AUTO3_MAX, XPP_SETP_AUTO3_SHUTTER,
};

#ifdef XPP_RECIPES_CUSTOM_PROFILE_COVERS
int recipes_carries_setting(unsigned int setting)
{
    return XPP_RECIPES_CUSTOM_PROFILE_COVERS(setting);
}
#endif
const char *const rx_field_labels[RX_FIELDS] = {
    "FILM", "DR", "WB", "K", "WB R", "WB B", "HIGHLIGHT", "SHADOW", "COLOR", "SHARP", "NR", "GRAIN",
    "A3 BASE", "A3 MAX", "A3 SHUT",
};

/* The menu table that offers a field's keys; Kelvin's is WB's child (rx_kelvin_table). */
static const char *menu_table(int field)
{
    switch (field) {
    case RX_FILM: return recmenu_fsim_table;
    case RX_DR: return recmenu_drange_table;
    case RX_WB: return recmenu_wb_table;
    case RX_HIGHLIGHT: return recmenu_highlight_table;
    case RX_SHADOW: return recmenu_shadow_table;
    case RX_COLOR: return recmenu_stillcolor_table;
    case RX_SHARPNESS: return recmenu_sharpness_table;
    case RX_NR: return recmenu_nr_table;
    case RX_GRAIN: return recmenu_grain_table;
    default: return 0;
    }
}
/* Menu table words: +0 header (setting << 16 | kind), +0x10 rows {key, child} ended by ROW_END. */
static unsigned int header_setting(const char *table) { return *(const unsigned int *)table >> 16; }
extern const unsigned int *hide_films_full_rows(void) __attribute__((weak));   /* hide-films: the unfiltered film rows */
static const unsigned int *rows_of(const char *table) { return *(const unsigned int *const *)(table + 0x10); }

/* The child table of the WB row that opens the Kelvin list (its header names XPP_SETP_KELVIN). */
static const char *kelvin_table(void)
{
    const unsigned int *row = rows_of(recmenu_wb_table);
    for (; row && row[0] != ROW_END; row += 2)
        if (row[1] && header_setting((const char *)row[1]) == XPP_SETP_KELVIN) return (const char *)row[1];
    return 0;
}

static const unsigned int *conv_row(int field, int key);
/* The setting whose apply writes `key` for this field: a film key on a sub-list (MONOCHROME or
 * ACROS filters) is that list's setting (0x1d8 / 0x1d7 apply both it and the film, 0x14bfde8 /
 * 0x14bfe1c); 0 when no row the camera serves offers the key. */
static unsigned int offered_setting(int field, int key)
{
    const char *table = field == RX_KELVIN ? kelvin_table() : menu_table(field);
    const unsigned int *row;
    if (key < 0) return 0;
    if (field == RX_RED || field == RX_BLUE) return key <= 18 ? settings[field] : 0;   /* -9..+9 */
    /* The AUTO ISO presets are edited through proxy rows (ISOAUTO_SET_BASE 0xe6ea28, _MAX
     * 0xe63c78, _LOWSPD_SHUT 0xe620d0 offer every row of the shared conversion tables), so every
     * row with a value is offered. */
    if (field >= RX_AUTO3_BASE) return conv_row(field, key) ? settings[field] : 0;
    if (!table || header_setting(table) != settings[field]) return 0;
    /* A recipe's film does not depend on picker visibility: hide-films hides rows in the live lists only, so the
     * film is validated against the full row list (the same rows and sub-lists), then applied as usual. */
    row = field == RX_FILM && hide_films_full_rows && hide_films_full_rows() ? hide_films_full_rows() : rows_of(table);
    for (; row && row[0] != ROW_END; row += 2) {
        if (row[0] == (unsigned int)key) return settings[field];
        if (field == RX_FILM && row[1]) {
            const unsigned int *sub = rows_of((const char *)row[1]);
            for (; sub && sub[0] != ROW_END; sub += 2)
                if (sub[0] == (unsigned int)key) return header_setting((const char *)row[1]);
        }
    }
    return 0;
}

/* Conversion row `key` of the field's live table, or 0. */
static const unsigned int *conv_row(int field, int key)
{
    return FM_RecipeCode_row(setp_conv_tables[settings[field]], key);
}
static int film_code_for_body_id(int id);
static int film_body_id_for_code(int code);
static int append_builtin_films(int *values, int max, int count);
int rx_key_value(int field, int key, int *value)
{
#ifdef XPP_RECIPES_CARD_FILMS
    if (field == RX_FILM && (*value = FM_XppFilm_cardIdForKey(key)) >= 0) return 1;
#endif
    if (field == RX_FILM && FM_filmIdForKey) {
        int code = film_code_for_body_id(FM_filmIdForKey((unsigned int)key));
        if (code >= 0) { *value = code; return 1; }
    }
    if (field == RX_FILM && key == RX_FILM_NEUTRAL_KEY) { *value = RX_FILM_NEUTRAL; return 1; }
    return FM_RecipeCode_atRow(setp_conv_tables[settings[field]], key, value);
}
int rx_field_key(int field, int value)
{
    int key, v;
#ifdef XPP_RECIPES_CARD_FILMS
    if (field == RX_FILM && FM_XppFilm_isCardId(value))
        return FM_filmCardKeyForId ? FM_filmCardKeyForId((unsigned int)value) : -1;
#endif
    if (field == RX_FILM && FM_filmKeyForId) {
        int id = film_body_id_for_code(value);
        int builtin = id >= 0 ? FM_filmKeyForId((unsigned int)id) : -1;
        if (builtin >= 0 && offered_setting(field, builtin)) return builtin;
    }
    for (key = 0; key < CONV_ROWS_MAX; ++key) {
        if (!conv_row(field, key)) break;
        if (rx_key_value(field, key, &v) && v == value && offered_setting(field, key)) return key;
    }
    return -1;
}
/* Every value whose first offered key is its own (a value two rows carry is listed once). */
int rx_field_choices(int field, int *values, int max)
{
    int key, v, n = 0;
    for (key = 0; key < CONV_ROWS_MAX && n < max && conv_row(field, key); ++key)
        if (rx_key_value(field, key, &v) && rx_field_key(field, v) == key) values[n++] = v;
#ifdef XPP_RECIPES_CARD_FILMS
    if (field == RX_FILM)
        for (v = FILM_USER_FIRST; v <= FILM_USER_LAST && n < max; ++v)
            if (rx_field_key(field, v) >= 0) values[n++] = v;
#endif
    if (field == RX_FILM) n = append_builtin_films(values, max, n);
    return n;
}
static int tone_axis(int field) { return field == RX_HIGHLIGHT ? 0 : field == RX_SHADOW ? 1 : -1; }
int rx_setting_key(unsigned int setting)
{
    unsigned int key = FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, get_fn)(setting);
    return key < CONV_ROWS_MAX ? (int)key : -1;
}
int rx_current_key(int field)
{
#ifdef XPP_RECIPES_CARD_FILMS
    if (field == RX_FILM && FM_filmCurrentKey) {
        int key = FM_filmCurrentKey();
        if (FM_XppFilm_cardIdForKey(key) >= 0 || (FM_filmIdForKey && FM_filmIdForKey((unsigned int)key) >= 0)) return key;
    }
#else
    if (field == RX_FILM && FM_filmCurrentKey) {
        int key = FM_filmCurrentKey();
        if (FM_filmIdForKey && FM_filmIdForKey((unsigned int)key) >= 0) return key;
    }
#endif
    unsigned int key = FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, get_fn)(settings[field]);
    return key < CONV_ROWS_MAX ? (int)key : -1;
}
/* film-sims (weak): lib/menu's notice of a film property applied. The mods' applies go past lib/menu's hook (the
 * neutral rule's origin guard, menu.c), so a film is reported here: film-sims' tracking starts again if it had stopped
 * and records the real added film (a load, or the slot PIN TO writes) in SETTINGS.JSN; NAND gets PROVIA for it. */
extern void xpp_menu_apply_seen(unsigned int property, unsigned int key) __attribute__((weak));
#ifdef XPP_RECIPES_FILES
extern int FM_DRangePriority_recipeHeldKey(unsigned int setting) __attribute__((weak));
extern int FM_ToneSteps_applyRecipe(unsigned int axis, int half, int persist) __attribute__((weak));
extern void FM_ToneSteps_commitRecipe(void) __attribute__((weak));

static int held_key(int field)
{
    return FM_DRangePriority_recipeHeldKey ? FM_DRangePriority_recipeHeldKey(settings[field]) : -1;
}
static int global_priority_holds(int field)
{
    return FM_CustomSetting_isGlobal(FM_CUSTOM_D_RANGE_PRIORITY) && held_key(field) >= 0;
}
void rx_custom_values(const struct rx_recipe *recipe, struct FM_CustomValues *values)
{
    *values = recipe->custom;
    values->value[FM_CUSTOM_VALUE_COLOR_CHROME_EFFECT] = recipe->chrome_effect >= 0 ? recipe->chrome_effect : 0;
    values->value[FM_CUSTOM_VALUE_COLOR_CHROME_FX_BLUE] = recipe->chrome_blue >= 0 ? recipe->chrome_blue : 0;
    values->value[FM_CUSTOM_VALUE_MIST_TYPE] = (signed char)recipe->mist_type;
    values->value[FM_CUSTOM_VALUE_MIST_GRADE] = recipe->mist_grade <= 4 ? (signed char)recipe->mist_grade : 0;
}
#endif
static void apply_key(int field, int key)
{
    unsigned int setting = offered_setting(field, key);
    if (!setting) return;
    if (field == RX_FILM && FM_filmIdForKey && FM_filmIdForKey((unsigned int)key) >= 0 && FM_filmRestoreBuiltin) {
        FM_filmRestoreBuiltin((unsigned int)key);
    } else {
        if (field == RX_FILM && FM_filmClearChoice) FM_filmClearChoice();
        FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, apply_fn)(setting, (unsigned int)key);
    }
    if (field == RX_FILM && xpp_menu_apply_seen) xpp_menu_apply_seen(setting, (unsigned int)key);
}
#ifdef XPP_RECIPES_CARD_FILMS
static int apply_card_film(int id, int slot_copy)
{
    if (FM_filmApplyCard) {
        FM_filmApplyCard(!slot_copy && FM_XppFilm_isCardId(id) ? (unsigned int)id : 0);
    } else {
        /* The X-T20 underlay is native key 0, even when its picker row is hidden. */
        FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, apply_fn)(XPP_SETP_FILM_SIM, 0);
    }
    return !slot_copy && FM_XppFilm_cardIdForKey(rx_current_key(RX_FILM)) == id;
}
#endif
/* The value the camera has now: the key's c3 value, or with tone-steps HIGHLIGHT/SHADOW's half step (tenths). */
int rx_current_value(int field, int *value)
{
    int key, axis = tone_axis(field);
    key = rx_current_key(field);
    if (key < 0) return 0;
    if (axis >= 0 && RX_TONE_STEPS) { *value = tone_steps_xpp_current((unsigned int)axis, (unsigned int)key) * 5; return 1; }
    return rx_key_value(field, key, value);
}
/* A HIGHLIGHT/SHADOW value in tenths through tone-steps: its whole stock value toward zero must be one the
 * camera offers (the menu row), then tone-steps applies it and keeps the half step. 1 when it is now set. */
static int apply_tone(int field, int tenths, int persist)
{
    int axis = tone_axis(field), under = tenths / 10, v;
    if (tenths % 5 || rx_field_key(field, under * 10) < 0) return 0;
#ifdef XPP_RECIPES_FILES
    if (FM_ToneSteps_applyRecipe) {
        if (!FM_ToneSteps_applyRecipe((unsigned int)axis, tenths / 5, persist)) return 0;
        return rx_current_value(field, &v) && v == tenths;
    }
#else
    (void)persist;
#endif
    if (!tone_steps_xpp_select((unsigned int)axis, tenths / 5)) return 0;
    return rx_current_value(field, &v) && v == tenths;
}

/* MIST FILTER and HALATION as recipes carry them (recipes_xpp.h). */
int rx_effect_get(unsigned int id, int *first, int *second)
{
    int values[FM_CUSTOM_SETTING_VALUES_MAX] = {0}, carried = FM_CustomSetting_current(id, values);
    *first = carried ? values[0] : 0;
    *second = carried ? values[1] : 0;
    return carried;
}
void rx_effect_set(unsigned int id, int first, int second, int persist)
{
    int values[FM_CUSTOM_SETTING_VALUES_MAX] = {0};
    (void)FM_CustomSetting_current(id, values);
    values[0] = first;
    values[1] = second;
    (void)FM_CustomSetting_apply(id, values, persist);
}
unsigned int rx_effect_snapshot(unsigned int id)
{
    const struct FM_CustomSetting *setting = FM_CustomSetting_owner(id);
    return setting ? setting->snapshot() : 0;
}
void rx_effect_restore(unsigned int id, unsigned int snapshot)
{
    const struct FM_CustomSetting *setting = FM_CustomSetting_owner(id);
    if (setting) setting->restore(snapshot);
}

int rx_chrome_get(int *effect, int *blue)
{
    return rx_effect_get(FM_CUSTOM_COLOR_CHROME, effect, blue);
}
void rx_chrome_set(int effect, int blue)
{
    int e, b;
    if (!rx_chrome_get(&e, &b)) return;
    if (effect < 0) effect = e;
    if (blue < 0) blue = b;
    if (effect != e || blue != b) rx_effect_set(FM_CUSTOM_COLOR_CHROME, effect, blue, 0);
}

static int wb_is_kelvin(int wb_key)
{
    int v;
    return rx_key_value(RX_WB, wb_key, &v) && v == FM_RECIPE_CODE_KELVIN;
}
/* Every field the recipe names that the camera offers, in field order (WB, then Kelvin when
 * the WB is K, then the R/B shift of that mode through the current-mode shift settings). */
static int mist_held;                           /* rx_write_slot: MIST FILTER and the tone effects are not slot settings */
static int apply_recipe(const struct rx_recipe *r, int persist)
{
    int field, applied = 0, key, wb = -1;
#ifdef XPP_RECIPES_FILES
    struct FM_CustomValues values;
    if (!mist_held) FM_CustomSettings_release();
#endif
    for (field = 0; field < RX_FIELDS; ++field) {
        if (!(r->present & 1u << field)) continue;
        if (RX_ISO_FIELDS >> field & 1) continue;   /* ISO RECIPE holds them (isor.c): no AUTO slot is written */
#ifdef XPP_RECIPES_CARD_FILMS
        if (field == RX_FILM && (FM_XppFilm_isCardId(r->value[field]) || r->value[field] == RX_FILM_MISSING)) {
            applied += apply_card_film(r->value[field], mist_held);
            continue;
        }
#endif
#ifdef XPP_RECIPES_FILES
        if (global_priority_holds(field)) continue;
#endif
        if (field == RX_KELVIN && !wb_is_kelvin(wb >= 0 ? wb : rx_current_key(RX_WB))) continue;
        if (tone_axis(field) >= 0 && RX_TONE_STEPS) {
#ifdef XPP_RECIPES_FILES
            if (mist_held) {
                key = rx_field_key(field, r->value[field] / 10 * 10);
                if (key >= 0) apply_key(field, key);
                continue;
            }
#endif
            applied += apply_tone(field, r->value[field], persist);
            continue;
        }
        key = rx_field_key(field, r->value[field]);
        if (key < 0) continue;
        if (field == RX_WB) wb = key;
        apply_key(field, key);
        applied += rx_current_key(field) == key;
    }
#ifdef XPP_RECIPES_FILES
    if (!mist_held) {
        rx_custom_values(r, &values);
        FM_CustomSettings_apply(&values, persist, FM_CUSTOM_RECALL);
    }
#else
    if (r->chrome_effect >= 0 || r->chrome_blue >= 0) rx_chrome_set(r->chrome_effect, r->chrome_blue);
    if (RX_MIST_MOD && !mist_held && r->mist_type <= 2 && r->mist_grade <= 4) {
        rx_effect_set(FM_CUSTOM_MIST, r->mist_type, r->mist_grade, persist);
        ++applied;
    }
    if (RX_HALO_MOD && !mist_held && r->halo_strength <= 4 && r->halo_color <= 2) {
        rx_effect_set(FM_CUSTOM_HALATION, r->halo_strength, r->halo_color, persist);
        ++applied;
    }
#endif
    if (RX_TONE_MOD && !mist_held && r->tone != RX_TONE_UNNAMED && x70_tone_recipe_valid(r->tone)) {
        x70_tone_recipe_apply(r->tone, persist);
        ++applied;
    }
#ifdef XPP_RECIPES_EDITOR
    if (!mist_held) rx_lut_set(r->lut, r->lut_amount, persist);
#endif
    return applied;
}
int rx_apply(const struct rx_recipe *r) { return apply_recipe(r, 1); }
int rx_preview(const struct rx_recipe *r) { return apply_recipe(r, 0); }
#ifdef XPP_RECIPES_FILES
void rx_commit_preview(const struct rx_recipe *r)
{
    struct FM_CustomValues values;
    rx_custom_values(r, &values);
    FM_CustomSettings_apply(&values, 1, FM_CUSTOM_RECALL);
    if (RX_TONE_MOD && r->tone != RX_TONE_UNNAMED && x70_tone_recipe_valid(r->tone))
        x70_tone_recipe_apply(r->tone, 1);
    if (FM_ToneSteps_commitRecipe && (r->present & (1u << RX_HIGHLIGHT | 1u << RX_SHADOW)))
        FM_ToneSteps_commitRecipe();
#ifdef XPP_RECIPES_EDITOR
    rx_lut_set(r->lut, r->lut_amount, 1);
#endif
    rx_isor_apply(r);
}
#endif
/* "OFF", or the type and grade as the menu shows them ("BLACK 1/4"), the X70's recipe review text. */
/* The X70's review texts (recipes/settings.c tone_texts). */
const char *const rx_tone_labels[4] = {"VIGNETTE", "HIGHLIGHT ROLLOFF", "MONOCHROMATIC COLOR", "SPLIT TONING"};
void rx_tone_texts(unsigned int word, char out[4][12])
{
    static const char *const grades[] = {"OFF", "WEAK", "MEDIUM", "STRONG"}, *const levels[] = {"OFF", "WEAK", "STRONG"};
    struct x70_tone_settings t;
    x70_tone_unpack(x70_tone_recipe_valid(word) ? word : X70_TONE_RECIPE_OFF, &t);
    strcpy(out[0], grades[t.vignette & 3]);
    strcpy(out[1], levels[t.rolloff % 3]);
    strcpy(out[2], "WC+0 MG+0");
    out[2][2] = t.wc < 0 ? '-' : '+';
    out[2][3] = (char)('0' + (t.wc < 0 ? -t.wc : t.wc));
    out[2][7] = t.mg < 0 ? '-' : '+';
    out[2][8] = (char)('0' + (t.mg < 0 ? -t.mg : t.mg));
    if (!t.wc && !t.mg) strcpy(out[2], "OFF");
    strcpy(out[3], t.shadow || t.highlight ? "ON" : "OFF");
}
#ifndef XPP_RECIPES_FILES
const char *rx_halo_text(int strength, int color)
{
    static const char *const texts[3][5] = {
        {"OFF", "WEAK WARM", "MEDIUM WARM", "STRONG WARM", "ULTRA WARM"},
        {"OFF", "WEAK NEUTRAL", "MEDIUM NEUTRAL", "STRONG NEUTRAL", "ULTRA NEUTRAL"},
        {"OFF", "WEAK RED", "MEDIUM RED", "STRONG RED", "ULTRA RED"}};
    return color >= 0 && color < 3 && strength >= 0 && strength < 5 ? texts[color][strength] : "OFF";
}
#endif

const char *rx_mist_text(int type, int grade)
{
    static const char *const texts[3][5] = {
        {"OFF", "BLACK 1/8", "BLACK 1/4", "BLACK 1/2", "BLACK 1"},
        {"OFF", "WHITE 1/8", "WHITE 1/4", "WHITE 1/2", "WHITE 1"},
        {"OFF", "WARM 1/8", "WARM 1/4", "WARM 1/2", "WARM 1"}};
    return type >= 0 && type < 3 && grade >= 0 && grade < 5 ? texts[type][grade] : "OFF";
}

unsigned int rx_changes(const struct rx_recipe *r)
{
    unsigned int mask = 0;
    int field, key;
#ifdef XPP_RECIPES_FILES
    struct FM_CustomValues values;
    rx_custom_values(r, &values);
    if (FM_CustomSettings_differences(&values, 0)) mask |= 1u << RX_MOD_SETTINGS;
#else
    int e, b;
#endif
#ifdef XPP_RECIPES_EDITOR
    unsigned char amount;
    const unsigned int lut = rx_lut_current(&amount);
    if (lut != r->lut ? !rx_lut_missing(r->lut) : lut && amount != r->lut_amount) mask |= 1u << RX_FILM;
#endif
    for (field = 0; field < RX_FIELDS; ++field) {
        if (!(r->present & 1u << field)) continue;
#ifdef XPP_RECIPES_EDITOR
        if (field == RX_FILM && lut && lut == r->lut) continue;     /* the LUT put its own base there */
#endif
        if (RX_ISO_FIELDS >> field & 1) continue;   /* compared as one ISO setting below */
#ifdef XPP_RECIPES_CARD_FILMS
        if (field == RX_FILM && (FM_XppFilm_isCardId(r->value[field]) || r->value[field] == RX_FILM_MISSING)) {
            if (FM_XppFilm_cardIdForKey(rx_current_key(field)) != r->value[field]) mask |= 1u << field;
            continue;
        }
#endif
#ifdef XPP_RECIPES_FILES
        if (global_priority_holds(field)) continue;
        if (held_key(field) >= 0) {
            int live;
            if (rx_key_value(field, held_key(field), &live) && live != r->value[field]) mask |= 1u << field;
            continue;
        }
#endif
        if (field == RX_KELVIN && !wb_is_kelvin(rx_current_key(RX_WB))) continue;
        if (tone_axis(field) >= 0 && RX_TONE_STEPS) {
            int now;
            if (rx_field_key(field, r->value[field] / 10 * 10) >= 0 && rx_current_value(field, &now) && now != r->value[field])
                mask |= 1u << field;
            continue;
        }
        key = rx_field_key(field, r->value[field]);
        if (key >= 0 && rx_current_key(field) != key) mask |= 1u << field;
    }
    /* ISO RECIPE: the recipe's AUTO ISO against the state (a fixed ISO is the dial's: not compared). */
    if (r->iso < 0 && r->present & 1u << RX_AUTO3_MAX && rx_isor_get() != rx_isor_pack(r)) mask |= 1u << RX_AUTO3_MAX;
#ifndef XPP_RECIPES_FILES
    if (rx_chrome_get(&e, &b) && ((r->chrome_effect >= 0 && r->chrome_effect != e) ||
                                  (r->chrome_blue >= 0 && r->chrome_blue != b)))
        mask |= 1u << RX_CHROME;
    if (RX_MIST_MOD && r->mist_grade <= 4 &&
        (!rx_effect_get(FM_CUSTOM_MIST, &e, &b) || e != r->mist_type || b != r->mist_grade))
        mask |= 1u << RX_MIST;
    if (RX_HALO_MOD && r->halo_strength <= 4 &&
        (!rx_effect_get(FM_CUSTOM_HALATION, &e, &b) || e != r->halo_strength || (r->halo_strength && b != r->halo_color)))
        mask |= 1u << RX_HALO;
#endif
    if (RX_TONE_MOD && r->tone != RX_TONE_UNNAMED) {
        unsigned int word;
        if (!x70_tone_recipe_current(&word) || word != r->tone) mask |= 1u << RX_TONE;
    }
    return mask;
}

void rx_capture(struct rx_recipe *r)
{
    int field, v, e, b;
    /* ISO and the AUTO presets are exposure policy, not look: a capture keeps what the recipe
     * already says about them (a save keeps the file's own "up to X", as the X70 does). */
    r->present &= RX_ISO_FIELDS;
    for (field = 0; field < RX_FIELDS; ++field) {
        if (RX_ISO_FIELDS >> field & 1) continue;
#ifdef XPP_RECIPES_FILES
        if (held_key(field) >= 0) {
            if (rx_key_value(field, held_key(field), &v)) { r->value[field] = v; r->present |= 1u << field; }
            continue;
        }
#endif
        if (rx_current_value(field, &v)) { r->value[field] = v; r->present |= 1u << field; }
    }
    if (!(r->present & 1u << RX_WB) || r->value[RX_WB] != 0x8007) r->present &= ~(1u << RX_KELVIN);
#ifdef XPP_RECIPES_FILES
    (void)FM_CustomSettings_capture(&r->custom, 0);
#endif

#ifdef XPP_RECIPES_FILES
    if (FM_CustomSetting_controlled(FM_CUSTOM_COLOR_CHROME) && rx_chrome_get(&e, &b)) {
        r->chrome_effect = (signed char)e;
        r->chrome_blue = (signed char)b;
    }
    if (FM_CustomSetting_controlled(FM_CUSTOM_MIST)) {
        r->mist_type = (unsigned char)r->custom.value[FM_CUSTOM_VALUE_MIST_TYPE];
        r->mist_grade = (unsigned char)r->custom.value[FM_CUSTOM_VALUE_MIST_GRADE];
    }
#else
    r->chrome_effect = r->chrome_blue = -1;
    if (rx_chrome_get(&e, &b)) { r->chrome_effect = (signed char)e; r->chrome_blue = (signed char)b; }
    r->mist_type = r->mist_grade = 0;
    if (RX_MIST_MOD && rx_effect_get(FM_CUSTOM_MIST, &e, &b)) { r->mist_type = (unsigned char)e; r->mist_grade = (unsigned char)b; }
    r->halo_strength = r->halo_color = 0;
    if (RX_HALO_MOD && rx_effect_get(FM_CUSTOM_HALATION, &e, &b)) { r->halo_strength = (unsigned char)e; r->halo_color = (unsigned char)b; }
#endif
#ifdef XPP_RECIPES_EDITOR
    if (!rx_lut_missing(r->lut)) r->lut = rx_lut_current(&r->lut_amount);
#endif
    r->tone = X70_TONE_RECIPE_OFF;
    if (RX_TONE_MOD) (void)x70_tone_recipe_current(&r->tone);
    r->skipped = 0;
}

void rx_snapshot_take(struct rx_snapshot *s)
{
    int field;
    for (field = 0; field < RX_FIELDS; ++field) s->key[field] = rx_current_key(field);
#ifdef XPP_RECIPES_CARD_FILMS
    s->film_identity = FM_filmCurrentIdentity ? FM_filmCurrentIdentity() : -1;
#endif
#ifdef XPP_RECIPES_FILES
    FM_CustomSettings_snapshot(&s->custom, FM_CUSTOM_RECALL);
#endif
    for (field = 0; field < 2; ++field)
        s->tone[field] = RX_TONE_STEPS && s->key[RX_HIGHLIGHT + field] >= 0 ?
            tone_steps_xpp_current((unsigned int)field, (unsigned int)s->key[RX_HIGHLIGHT + field]) : 0x7fff;
    if (!rx_chrome_get(&s->chrome_effect, &s->chrome_blue)) s->chrome_effect = s->chrome_blue = -1;
    s->loaded = rx_loaded;
    s->active = rx_active;
    s->isor = rx_isor_get();
    s->mist = RX_MIST_MOD ? rx_effect_snapshot(FM_CUSTOM_MIST) : 0;
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    s->halo = RX_HALO_MOD ? rx_effect_snapshot(FM_CUSTOM_HALATION) : 0;
#endif
#ifdef XPP_RECIPES_EDITOR
    s->lut = rx_lut_current(&s->lut_amount);
    s->look = *rx_active_look_params();
#endif
    s->tone_effects = X70_TONE_RECIPE_OFF;
    if (RX_TONE_MOD) (void)x70_tone_recipe_current(&s->tone_effects);
}
void rx_snapshot_restore(const struct rx_snapshot *s)
{
    int field, kelvin_wb;
#ifdef XPP_RECIPES_FILES
    FM_CustomSettings_release();
#endif
    /* A Kelvin value changed under another WB mode (a previewed K recipe): stock applies Kelvin
     * only as the K mode's value, so go through K, set it, and let the loop below put the WB
     * mode and then its shift back. */
    if (s->key[RX_KELVIN] >= 0 && s->key[RX_WB] >= 0 && !wb_is_kelvin(s->key[RX_WB]) &&
        rx_current_key(RX_KELVIN) != s->key[RX_KELVIN] && (kelvin_wb = rx_field_key(RX_WB, FM_RECIPE_CODE_KELVIN)) >= 0) {
        apply_key(RX_WB, kelvin_wb);
        apply_key(RX_KELVIN, s->key[RX_KELVIN]);
    }
    for (field = 0; field < RX_FIELDS; ++field) {
#ifdef XPP_RECIPES_CARD_FILMS
        if (field == RX_FILM && s->film_identity >= 0) {
            if (FM_XppFilm_isCardId(s->film_identity))
                (void)apply_card_film(s->film_identity, 0);
            else if (FM_filmRestoreBuiltin)
                FM_filmRestoreBuiltin((unsigned int)s->film_identity);
            continue;
        }
#endif
#ifdef XPP_RECIPES_FILES
        if (global_priority_holds(field)) continue;
#endif
        if (s->key[field] < 0 || RX_ISO_FIELDS >> field & 1) continue;   /* no AUTO slot is written: none to put back */
        /* Kelvin is applied only under a K white balance (stock's Kelvin apply also resets the
         * live WB shift, 0x14c00ec..; the case above handles another mode). Every key is applied
         * again, equal or not, so the shift applies after the WB and Kelvin applies. */
        if (field == RX_KELVIN && !wb_is_kelvin(s->key[RX_WB])) continue;
        if (tone_axis(field) >= 0 && RX_TONE_STEPS && s->tone[tone_axis(field)] != 0x7fff) {
#ifdef XPP_RECIPES_FILES
            if (FM_ToneSteps_applyRecipe) {
                (void)FM_ToneSteps_applyRecipe((unsigned int)tone_axis(field), s->tone[tone_axis(field)], 0);
                continue;
            }
#endif
            (void)tone_steps_xpp_select((unsigned int)tone_axis(field), s->tone[tone_axis(field)]);   /* the half step too */
            continue;
        }
        apply_key(field, s->key[field]);
    }
#ifdef XPP_RECIPES_FILES
    FM_CustomSettings_restore(&s->custom);
#else
    if (s->chrome_effect >= 0) rx_chrome_set(s->chrome_effect, s->chrome_blue);
    if (RX_MIST_MOD) rx_effect_restore(FM_CUSTOM_MIST, s->mist);
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    if (RX_HALO_MOD) rx_effect_restore(FM_CUSTOM_HALATION, s->halo);
#endif
#endif
    if (RX_TONE_MOD) x70_tone_recipe_apply(s->tone_effects, 0);
#ifdef XPP_RECIPES_EDITOR
    rx_lut_set(s->lut, s->lut_amount, 1);         /* the film above ended it for good */
    rx_active_look_sync(&s->look);
#endif
    rx_isor_put(s->isor);
    rx_loaded = s->loaded;
    rx_active = s->active;
}

/* ---- the neutral look (, the X70's recipes_apply_neutral) ---- */
X70_SHARED unsigned int rx_neutral_refused;
static int has_code(int field, int value)       /* a conversion row carries the value */
{
    int key, v;
    for (key = 0; key < CONV_ROWS_MAX && conv_row(field, key); ++key)
        if (rx_key_value(field, key, &v) && v == value) return 1;
    return 0;
}
int rx_apply_neutral(void)
{
    struct rx_recipe n;
    int field;
    memset(&n, 0, sizeof n);
    n.present = 1u << RX_DR | 1u << RX_WB | 1u << RX_RED | 1u << RX_BLUE | 1u << RX_HIGHLIGHT | 1u << RX_SHADOW |
        1u << RX_COLOR | 1u << RX_SHARPNESS | 1u << RX_NR | 1u << RX_GRAIN;
    n.value[RX_DR] = 100;                       /* DR100, the stock default */
    n.value[RX_WB] = 2;                         /* AUTO */
    n.value[RX_NR] = 0x2000;                    /* NR 0 */
    n.value[RX_GRAIN] = 1;                      /* OFF */
    n.chrome_effect = n.chrome_blue = 0;        /* OFF / OFF */
    n.mist_grade = RX_MIST_UNNAMED;             /* MIST FILTER is not part of the neutral look (the X70 keeps it) */
    n.tone = RX_TONE_UNNAMED;                   /* nor are the tone effects (the X70 keeps them) */
    n.iso = 0;
    /* Every value must map before anything is written (the X70 refuses the whole look, never writes code 0). */
    rx_neutral_refused = 0;
    for (field = 0; field < RX_FIELDS; ++field)
        if (n.present >> field & 1 && !has_code(field, n.value[field])) rx_neutral_refused |= 1u << field;
    if (rx_neutral_refused) return -4;
    if (!rx_changes(&n)) return 0;              /* already neutral: no stock call (a film list scrolled) */
    return rx_apply(&n);                        /* a value the camera does not offer now is left as it is */
}

/* ---- C1-C7 (PIN TO): the slot gets the recipe as stock's own CUSTOM SET SAVE would store it after a load (rx_save_slot,
 * menu.c: custom_profile_copy(8, slot, 0)); the settings before it are put back. ui task only. */
int rx_write_slot(const struct rx_recipe *r, int slot)
{
    struct rx_snapshot before;
    int applied, result;
    if (slot < 0 || slot >= 7) return -22;
    rx_snapshot_take(&before);
    mist_held = 1;                              /* no slot holds MIST FILTER or the tone effects: left as they are */
    applied = rx_preview(r);                    /* validated keys only (stock's own apply), as a load */
    mist_held = 0;
    result = rx_save_slot(slot);
    rx_snapshot_restore(&before);
    return result ? result : applied;
}

/* Films by remote code: the recipe pages' text, the full name in capitals (the X70's group and page names), and the
 * id of a film film-sims adds. */
static const struct { const char *display; short body_id; } films[] = {
    [1] = {"PROVIA", 0}, {"VELVIA", 0}, {"ASTIA", 0}, {"PRO NEG. HI", 0}, {"PRO NEG. STD", 0},
    {"MONOCHROME STD", 0}, {"MONOCHROME YELLOW", 0}, {"MONOCHROME RED", 0}, {"MONOCHROME GREEN", 0}, {"SEPIA", 0},
    {"CLASSIC CHROME", 0}, {"ACROS", 0}, {"ACROS YELLOW", 0}, {"ACROS RED", 0}, {"ACROS GREEN", 0},
    {"ETERNA", 14}, {"CLASSIC NEGATIVE", 15}, {"ETERNA BLEACH", 16}, {"NOSTALGIC NEGATIVE", 17}, {"REALA ACE", 18},
    {"LEICA X", 24},            /* film-sims' LEICA X (stored 24, key 28) */
    {"NEUTRAL", 19},
};
_Static_assert(sizeof films / sizeof films[0] == RX_FILM_NEUTRAL + 1, "every film code has its text");
/* A film some body of this generation can have: lib/recipe-codes also names later ones. */
static int film_of_generation(int code) { return code > 0 && code < (int)(sizeof films / sizeof films[0]); }
static int film_code_for_body_id(int id)
{
    unsigned int i;
    for (i = 0; i < sizeof films / sizeof films[0]; ++i)
        if (films[i].body_id && films[i].body_id == id) return (int)i;
    return -1;
}
static int film_body_id_for_code(int code)
{
    return film_of_generation(code) && films[code].body_id ? films[code].body_id : -1;
}
static int append_builtin_films(int *values, int max, int count)
{
    unsigned int i;
    for (i = 0; i < sizeof films / sizeof films[0] && count < max; ++i) {
        int code = (int)i, duplicate = 0, j;
        if (!films[i].body_id || rx_field_key(RX_FILM, code) < 0) continue;
        for (j = 0; j < count; ++j) if (values[j] == code) duplicate = 1;
        if (!duplicate) values[count++] = code;
    }
    return count;
}
/* CARD FILMS (film-sims-x100f cards.c, weak): a recipe names a card film by its file name (the X70's identity, e.g.
 * "205MYFILM.JSN") or its film name; its code is the card row's c3, XPP_FILM_CARD_FIRST_REMOTE + slot. Stock and added
 * names win (a card film called PROVIA stays PROVIA's). */
extern int film_card_slot_by_name(const char *name) __attribute__((weak));
extern const char *film_card_file(unsigned int slot) __attribute__((weak));
extern const char *film_card_name(unsigned int slot) __attribute__((weak));
#if defined(XPP_FILM_CARDS) && XPP_FILM_CARDS > 0
static int card_slot(int code)
{
    int slot = code - XPP_FILM_CARD_FIRST_REMOTE;
    return slot >= 0 && slot < XPP_FILM_CARDS && film_card_file && film_card_file((unsigned int)slot) ? slot : -1;
}
#else
static int card_slot(int code) { (void)code; return -1; }
#endif
int rx_film_code(const char *name)
{
    int code = FM_RecipeCode_film(name);
    if (film_of_generation(code)) return code;
#if defined(XPP_FILM_CARDS) && XPP_FILM_CARDS > 0
    if (film_card_slot_by_name) {
        int slot = film_card_slot_by_name(name);
        if (slot >= 0) return XPP_FILM_CARD_FIRST_REMOTE + slot;
    }
#endif
#ifdef XPP_RECIPES_CARD_FILMS
    int id = FM_FilmDocument_id ? FM_FilmDocument_id(name) : -1;
    if (id >= 0) return id;
    if (FM_filmCardName) {
        int number;
        for (number = FILM_USER_FIRST; number <= FILM_USER_LAST; ++number) {
            const char *display = FM_filmCardName((unsigned int)number);
            if (!display || !FM_RecipeName_equal(name, display)) continue;
            if (id >= 0) return -1;   /* Duplicate captions need a file name. */
            id = number;
        }
        return id;
    }
#endif
    return -1;
}
/* The name a recipe file stores: a card film's file name (as the X70 writes it). */
const char *rx_film_name(int code)
{
    int slot = card_slot(code);
#ifdef XPP_RECIPES_CARD_FILMS
    if (FM_XppFilm_isCardId(code)) {
        const char *file = FM_filmCardFile ? FM_filmCardFile((unsigned int)code) : 0;
        /* The legacy LEICAX recipe uses this name for the built-in film.
         * A user film at that file number can still be saved by number. */
        return file && FM_RecipeName_equal(file, "213LEICA.JSN") ? "213.JSN" : file;
    }
#endif
    if (slot >= 0) return film_card_file((unsigned int)slot);
    return FM_RecipeCode_filmName(code);
}
#ifdef XPP_RECIPES_EDITOR
/* The editor tells a film by its picker key, or a card film by its number; a recipe file by the names above. */
static const char *editor_film_name(unsigned int identity)
{
    int code;
    if (FM_XppFilm_isCardId((int)identity)) return rx_film_name((int)identity);
    return rx_key_value(RX_FILM, (int)identity, &code) ? rx_film_name(code) : 0;
}
static unsigned int editor_film_by_name(const char *name)
{
    const int code = rx_film_code(name), key = code <= 0 || FM_XppFilm_isCardId(code) ? code : rx_field_key(RX_FILM, code);
    return key > 0 ? (unsigned int)key : 0;
}
const struct FM_EditorRecipeJsonLookup rx_editor_lookup = {.film_name = editor_film_name, .film_by_name = editor_film_by_name};
#endif
int rx_film_isSdCard(int code)
{
#ifdef XPP_RECIPES_CARD_FILMS
    if (code >= 0 && FM_XppFilm_isCardId(code)) return 1;
#endif
    return card_slot(code) >= 0;
}
/* The name a recipe page or group shows: a card film's own (ALL CAPS) name. */
const char *rx_film_display(int code)
{
    int slot = card_slot(code);
#ifdef XPP_RECIPES_CARD_FILMS
    if (FM_XppFilm_isCardId(code)) return FM_filmCardName ? FM_filmCardName((unsigned int)code) : 0;
#endif
    if (slot >= 0) return film_card_name ? film_card_name((unsigned int)slot) : 0;
    return film_of_generation(code) ? films[code].display : 0;
}

/* FILM ICONS on the recipe pages (the X70's film badges): a film code's 36x36 picker icon (word 4 of its I.Q. picker
 * row) or its 150x42 value strip (word 1), from film-sims' full rows (hide-films' unfiltered copy when it has
 * filtered: a hidden film keeps its icon) and stock's ACROS / MONOCHROME sub-lists, looked up at each call: nothing
 * cached, and the ids are the picker's own, so the FILM ICONS pack (icon_data hook) answers them. 0: none. */
extern const unsigned int film_sims_recmenu_fsim_rows[][2] __attribute__((weak));
extern const unsigned int film_sims_recmenu_fsim_resources[][12] __attribute__((weak));
extern const unsigned int *hide_films_full_resources(void) __attribute__((weak));
enum { PICKER_WORD = 4, STRIP_WORD = 1, RES_WORDS = 12, PICKER_ROWS_MAX = 48 };
static unsigned int row_icon(const unsigned int *rows, const unsigned int *res, unsigned int key, int word, int depth)
{
    int i;
    for (i = 0; rows && res && i < PICKER_ROWS_MAX && rows[2 * i] != ROW_END; ++i) {
        const unsigned int *r = &rows[2 * i], *w = &res[RES_WORDS * i];
        if (r[1] && depth == 0) {               /* ACROS, MONOCHROME: the filters' sub-list (stock's table) */
            const char *sub = (const char *)r[1];
            unsigned int icon = row_icon(rows_of(sub), *(const unsigned int *const *)(sub + 0x14), key, word, 1);
            if (icon) return icon;
        } else if (r[0] == key) return w[word] >> 24 == 0xff ? w[word] : 0;
    }
    return 0;
}
unsigned int rx_film_icon(int code, int strip)
{
    const unsigned int *rows = hide_films_full_rows ? hide_films_full_rows() : 0, *res = 0;
    int key, v;
    if (!rx_film_display(code)) return 0;       /* an unknown film, or a card slot with no film loaded */
    if (rows && hide_films_full_resources) res = hide_films_full_resources();
    if (!rows || !res) {
        if (!film_sims_recmenu_fsim_rows || !film_sims_recmenu_fsim_resources) return 0;
        rows = film_sims_recmenu_fsim_rows[0];
        res = film_sims_recmenu_fsim_resources[0];
    }
    for (key = 0; key < CONV_ROWS_MAX && conv_row(RX_FILM, key); ++key)
        if (rx_key_value(RX_FILM, key, &v) && v == code)
            return row_icon(rows, res, (unsigned int)key, strip ? STRIP_WORD : PICKER_WORD, 0);
    key = rx_field_key(RX_FILM, code);
    return key < 0 ? 0 : row_icon(rows, res, (unsigned int)key, strip ? STRIP_WORD : PICKER_WORD, 0);
}

static void put(char *out, int size, int *n, const char *s)
{
    while (*s && *n < size - 1) out[(*n)++] = *s++;
    out[*n] = 0;
}
static void put_int(char *out, int size, int *n, int v, int sign)
{
    char digits[12];
    int i = 0;
    unsigned int u = v < 0 ? 0u - (unsigned int)v : (unsigned int)v;
    if (v < 0) put(out, size, n, "-");
    else if (sign && v > 0) put(out, size, n, "+");
    do { digits[i++] = (char)('0' + u % 10); u /= 10; } while (u && i < 11);
    while (i && *n < size - 1) out[(*n)++] = digits[--i];
    out[*n] = 0;
}
/* A short value text (review rows: at most 15 characters with the field). */
void rx_field_text(int field, int value, char *out, int size)
{
    static const struct { int code; const char *text; } wb[] = {
        {2, "AUTO"}, {4, "DAYLT"}, {0x8006, "SHADE"}, {0x8001, "FL1"}, {0x8002, "FL2"}, {0x8003, "FL3"},
        {6, "INCAN"}, {8, "UWATER"}, {0x8007, "K"}, {0x8008, "C1"}, {0x8009, "C2"}, {0x800a, "C3"},
    };
    unsigned int i;
    int n = 0;
    out[0] = 0;
    switch (field) {
    case RX_FILM:
        if (rx_film_display(value)) { put(out, size, &n, rx_film_display(value)); return; }
#ifdef XPP_RECIPES_CARD_FILMS
        if (FM_XppFilm_isCardId(value) || value == RX_FILM_MISSING) { put(out, size, &n, "MISSING FILM"); return; }
#endif
        break;
    case RX_WB:
        for (i = 0; i < sizeof wb / sizeof wb[0]; ++i) if (wb[i].code == value) { put(out, size, &n, wb[i].text); return; }
        break;
    case RX_DR:
        if (value == 65535) { put(out, size, &n, "AUTO"); return; }
        put_int(out, size, &n, value, 0);
        return;
    case RX_KELVIN: put_int(out, size, &n, value, 0); put(out, size, &n, "K"); return;
    case RX_RED: case RX_BLUE: put_int(out, size, &n, value, 1); return;
    case RX_HIGHLIGHT: case RX_SHADOW: case RX_COLOR: case RX_SHARPNESS:
        put(out, size, &n, value < 0 ? "-" : value > 0 ? "+" : "");   /* -0.5 keeps its sign */
        put_int(out, size, &n, (value < 0 ? -value : value) / 10, 0);
        if (value % 10) put(out, size, &n, ".5");
        return;
    case RX_NR:
        if (FM_RecipeCode_noiseReductionSteps(value, 9) == 9) break;
        put_int(out, size, &n, FM_RecipeCode_noiseReductionSteps(value, 0), 1);
        return;
    case RX_GRAIN: put(out, size, &n, value == 1 ? "OFF" : value == 2 ? "WEAK" : value == 3 ? "STRONG" : "?"); return;
    case RX_AUTO3_BASE: case RX_AUTO3_MAX: put_int(out, size, &n, value, 0); return;
    case RX_AUTO3_SHUTTER:                  /* c3 = 100000 / denominator */
        put(out, size, &n, "1/");
        put_int(out, size, &n, value > 0 ? (200000 / value + 1) / 2 : 0, 0);
        return;
    }
    put(out, size, &n, "?");
}
/* LEICA X (film-sims stored 24) carries its whole look in the film itself (lib/films/xt20: matrix, chroma and
 * Highlight -1; color-chrome: STRONG / STRONG on its shots), so picking it changes no camera setting, and nothing
 * here applies a recipe on a pick (the X70's neutral rule). Its companion recipe LEICAX.JSN carries only what a
 * film cannot (DR AUTO, NR -2, AUTO ISO 200-3200 at 1/60). */
#endif
