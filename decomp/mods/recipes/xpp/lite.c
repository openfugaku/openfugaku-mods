/* recipes-lite on the X-Processor Pro (first target x100f-212): one RECIPES row on the REC
 * menu's I.Q. page whose chooser lists FUJIMOD/RECIPES (*.JSN) by recipe name (the X70 recipe
 * format, parsed by lib/settings' generated recipe codec, so the X70 cards' files work) and
 * applies the chosen recipe's FILM SIMULATION, DYNAMIC RANGE, NOISE REDUCTION, HIGHLIGHT TONE and
 * SHADOW TONE through the stock apply routine (setp_apply_row's body, past lib/menu's hooks).
 * The X-E3 also applies named COLOR, SHARPNESS and WHITE BALANCE (including Kelvin and shifts).
 *
 * The recipe files are read-only. A value is
 * applied only when it is a row key of the list the camera serves for that setting now (the
 * header's rows pointer, +0x10); other fields, and values this body does not offer, are
 * skipped and counted (recipes_lite_skipped). Fields whose key encoding is not confirmed on
 * this body are skipped too: ISO and Auto ISO,
 * exposure compensation, and the mod effects (grain, Color Chrome, halation, clarity,
 * D RANGE PRIORITY). Targets with the tone-steps integration use it for fractional tones
 * and save those values through its SD settings section.
 * Key encodings, from the stock conversion tables (setp_conv_tables[code], rows {key, -,
 * key, value}, identical on X-T20 2.11 and X100F 2.12): DR keys 0..3 = AUTO (65535), 100, 200,
 * 400; HIGHLIGHT/SHADOW keys 0..6 = +4 .. -2 (values 40 .. -20, in tenths), so key = 4 - v;
 * NOISE REDUCTION key 0 = -4 (noise-reduction's measured LIKE key) with the rows listed
 * 8 .. 0, so key = v + 4. Film names map to this body's film keys. ACROS and MONOCHROME
 * filter variants, card films and unknown names are skipped.
 *
 * The chooser shows one NONE entry until recipes are available. The UI task refreshes
 * the count and labels after scanning the SD card.
 *
 */
#ifndef XPP_RECIPES_FULL    /* the full RECIPES body (catalog.c, fields.c, menu.c) replaces it */
#include <string.h>
#include "x70mod.h"
#include "x70_menu.h"
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#endif
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "xpp_menu_entries.h"
#include "../upgrade.h"
#include "fm_recipe_codes.h"
#include "fm_recipe_document.h"
#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
#include "x70_json.h"
#endif

#ifndef XPP_SETP_FILM_SIM
#define XPP_SETP_FILM_SIM 0x1d4         /* X-T20 defaults; a target header overrides them */
#endif
#ifndef XPP_SETP_DRANGE
#define XPP_SETP_DRANGE 0x1e0
#endif
#ifndef XPP_SETP_NR
#define XPP_SETP_NR 0x1ae
#endif

extern struct xpp_menu_list ui_shooting_menu_node;
extern const char recmenu_fsim_table[], recmenu_drange_table[], recmenu_nr_table[];
void setp_apply_row_hook_stock(void);
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);

#define RECIPES_LITE_SLOTS 16           /* XPP_MENU_VALUES */
enum { ROW_END = 0x7ffffffe, NONE = -1, TONE_NONE = -5 };
#ifndef XPP_SETP_HIGHLIGHT
#define XPP_SETP_HIGHLIGHT 0x1ed
#endif
#ifndef XPP_SETP_SHADOW
#define XPP_SETP_SHADOW 0x1ee
#endif
extern const char recmenu_highlight_table[], recmenu_shadow_table[];
#ifdef XPP_RECIPES_LITE_TONE_STEPS
extern int tone_steps_xpp_select(unsigned int axis, int half) __attribute__((weak));
#endif
#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
extern const unsigned int *const setp_conv_tables[];
extern const char recmenu_stillcolor_table[], recmenu_sharpness_table[];
extern const char recmenu_wb_table[], recmenu_wb_kelvin_table[];
void setp_effective_get_hook_stock(void);
typedef unsigned int setp_effective_get_fn(unsigned int);
enum { STOCK_COLOR, STOCK_SHARPNESS, STOCK_WB, STOCK_KELVIN, STOCK_WB_RED, STOCK_WB_BLUE, STOCK_FIELDS };
static const unsigned int stock_fields[STOCK_FIELDS] = {
    XPP_SETP_COLOR, XPP_SETP_SHARPNESS, XPP_SETP_WB, XPP_SETP_KELVIN, XPP_SETP_WB_RED, XPP_SETP_WB_BLUE,
};
#endif
struct lite {
    char name[XPP_MENU_LABEL];
    int film, dr, nr, highlight, shadow, skipped;
#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
    int stock_keys[STOCK_FIELDS];
#endif
};
X70_SHARED struct lite recipes_lite[RECIPES_LITE_SLOTS];
X70_SHARED volatile int recipes_lite_count, recipes_lite_state, recipes_lite_applied, recipes_lite_skipped;
static X70_SHARED struct FM_CardioJob job;
static X70_SHARED struct FM_CardioEntry entries[RECIPES_LITE_SLOTS + 4];
static X70_SHARED char text[FM_RECIPE_FILE_BYTES + 1];
static settings_recipe_t parsed;
static X70_SHARED struct x70_timer timer;
static int listed, next, loaded_count;
static int last_recipe = NONE;

/* Film keys by code (the film value lists' row keys; ETERNA and Classic Neg. are film-sims' 20/21). */
static int film_key(const char *name)
{
    switch (FM_RecipeCode_film(name)) {
    case 1: return 0;           /* PROVIA */
    case 2: return 3;           /* Velvia */
    case 3: return 1;           /* ASTIA */
    case 4: return 13;          /* PRO Neg. Hi */
    case 5: return 12;          /* PRO Neg. Std */
    case 10: return 5;          /* SEPIA */
    case 11: return 14;         /* CLASSIC CHROME */
    case 16: return 20;
    case FM_RECIPE_FILM_CLASSIC_NEGATIVE: return 21;
    case FM_RECIPE_FILM_LEICA_X: return 28;
    default: return NONE;
    }
}
/* DR: the X70 recipe keys (AUTO 0, 100 1, 200 2, 400 3), as d-range-priority uses them. */
static int dr_key(settings_recipe_dynamic_range_t dr)
{
    switch (dr) {
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_AUTO: return 0;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100: return 1;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_200: return 2;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_400: return 3;
    default: return NONE;
    }
}
/* HIGHLIGHT/SHADOW in half-step units. Stock keys 0..6 are the whole values +4..-2. */
static int tone_half(double value)
{
    int half;
    if (!(value >= -2 && value <= 4)) return TONE_NONE;
    half = (int)(value * 2);
    if (half != value * 2) return TONE_NONE;
#ifdef XPP_RECIPES_LITE_TONE_STEPS
    if (tone_steps_xpp_select) return half;
#endif
    return half % 2 == 0 ? half : TONE_NONE;
}
#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
static int decode_stock_fields(struct lite *r, const settings_recipe_t *v, int length)
{
    static const char *const paths[STOCK_FIELDS] = {
        "color", "sharpness", "white_balance.mode", "white_balance.kelvin",
        "white_balance.shift_red", "white_balance.shift_blue",
    };
    int present[STOCK_FIELDS], starts[STOCK_FIELDS], sizes[STOCK_FIELDS], field;
    int values[STOCK_FIELDS] = {
        v->color >= -4 && v->color <= 4 ? v->color * 10 : 41,
        v->sharpness >= -4 && v->sharpness <= 4 ? v->sharpness * 10 : 41,
        FM_RecipeCode_whiteBalance((int)v->white_balance.mode - 1),
        v->white_balance.kelvin, v->white_balance.shift_red, v->white_balance.shift_blue,
    };
    int result = x70_json_sections(FM_RecipeDocument_text(), length, paths, STOCK_FIELDS, present, starts, sizes);
    if (result) return result;
    for (field = 0; field < STOCK_FIELDS; ++field) {
        int key = NONE;
        if (present[field] == 1 && (field <= STOCK_WB || present[STOCK_WB] != 1 || r->stock_keys[STOCK_WB] != NONE))
            key = FM_RecipeCode_rowOf(setp_conv_tables[stock_fields[field]], values[field]);
        r->stock_keys[field] = key;
        r->skipped += present[field] == 1 && key == NONE;
    }
    return 0;
}
#endif

static int decode(struct lite *r, const settings_recipe_t *v, int length)
{
    unsigned int i;
    for (i = 0; i < XPP_MENU_LABEL - 1 && v->name[i]; ++i) r->name[i] = v->name[i];
    r->name[i] = 0;
    r->film = v->film_simulation[0] ? film_key(v->film_simulation) : NONE;
    r->dr = dr_key(v->dynamic_range);
    r->nr = v->noise_reduction >= -4 && v->noise_reduction <= 4 ? v->noise_reduction + 4 : NONE;   /* key 0 = -4 */
    r->highlight = tone_half(v->highlight);
    r->shadow = tone_half(v->shadow);
    r->skipped = (v->film_simulation[0] && r->film == NONE) +
        (v->shooting.iso != SETTINGS_RECIPE_SHOOTING_ISO_UNSET) +
        (v->shooting.auto_iso.preset_1.base != 0 || v->shooting.auto_iso.preset_2.base != 0 ||
         v->shooting.auto_iso.preset_3.base != 0) +
        (r->highlight == TONE_NONE) + (r->shadow == TONE_NONE) +
        (v->shooting.exposure_compensation != 0) + (v->clarity != 0) +
        (v->grain.roughness > SETTINGS_RECIPE_GRAIN_ROUGHNESS_OFF) +
        (v->color_chrome_effect > SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF ||
         v->color_chrome_fx_blue > SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF) +
        (v->d_range_priority > SETTINGS_RECIPE_D_RANGE_PRIORITY_OFF);
#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
    return decode_stock_fields(r, v, length);
#else
    (void)length;
    r->skipped += (v->color != 0) + (v->sharpness != 0) +
        (v->white_balance.mode != SETTINGS_RECIPE_WHITE_BALANCE_MODE_UNSET) +
        (v->white_balance.kelvin != 0) +
        (v->white_balance.shift_red != 0 || v->white_balance.shift_blue != 0);
    return 0;
#endif
}

/* A key the camera offers for the setting now: a row of the list its header serves. */
static int offered(const char *table, int key)
{
    const unsigned int *row = *(const unsigned int *const *)(table + 0x10);
    if (key < 0 || !row) return 0;
    for (; row[0] != ROW_END; row += 2) if (row[0] == (unsigned int)key) return 1;
    return 0;
}
static int apply_one(const char *table, unsigned int setting, int key)
{
    if (key == NONE) return 0;
    if (!offered(table, key)) { ++recipes_lite_skipped; return 0; }
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(setting, (unsigned int)key);
    return 1;
}

#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
static unsigned int current_key(unsigned int setting)
{
    return FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, setp_effective_get_fn)(setting);
}

/* R and B use the active WB mode's aliases even though they have no value list. */
static int apply_confirmed(const char *table, unsigned int setting, int key)
{
    if (key == NONE) return 0;
    if (!table || offered(table, key)) {
        FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(setting, (unsigned int)key);
        if (current_key(setting) == (unsigned int)key) return 1;
    }
    ++recipes_lite_skipped;
    return 0;
}

static int apply_white_balance(const int *keys)
{
    int applied = apply_confirmed(recmenu_wb_table, XPP_SETP_WB, keys[STOCK_WB]);
    if (keys[STOCK_WB] != NONE && !applied) {
        recipes_lite_skipped += (keys[STOCK_KELVIN] != NONE) +
            (keys[STOCK_WB_RED] != NONE) + (keys[STOCK_WB_BLUE] != NONE);
        return 0;
    }
    if (keys[STOCK_KELVIN] != NONE) {
        if (current_key(XPP_SETP_WB) == (unsigned int)FM_RecipeCode_rowOf(setp_conv_tables[XPP_SETP_WB], FM_RECIPE_CODE_KELVIN))
            applied += apply_confirmed(recmenu_wb_kelvin_table, XPP_SETP_KELVIN, keys[STOCK_KELVIN]);
        else
            ++recipes_lite_skipped;
    }
    applied += apply_confirmed(0, XPP_SETP_WB_RED, keys[STOCK_WB_RED]);
    applied += apply_confirmed(0, XPP_SETP_WB_BLUE, keys[STOCK_WB_BLUE]);
    return applied;
}
#endif

static int apply_tone(const char *table, unsigned int setting, unsigned int axis, int half)
{
    int key;
    if (half == TONE_NONE) return 0;
    key = 4 - half / 2;
#ifdef XPP_RECIPES_LITE_TONE_STEPS
    if (tone_steps_xpp_select) {
        if (offered(table, key) && tone_steps_xpp_select(axis, half)) return 1;
        ++recipes_lite_skipped;
        return 0;
    }
#else
    (void)axis;
#endif
    return apply_one(table, setting, key);
}

static unsigned int count(const struct x70_menu_item *item)
{
    unsigned int loaded = recipes_lite_count;
    (void)item;
    return loaded ? loaded : 1;
}

#ifdef FM_XT20_STOCK_MENU
#define RECIPE_ROW_LABEL "LOAD RECIPE"
#define RECIPE_EMPTY_LABEL "NO RECIPES ON CARD"
#define RECIPE_EMPTY_VALUE "SD CARD"
#else
#define RECIPE_ROW_LABEL "RECIPES"
#define RECIPE_EMPTY_LABEL "NONE (SD CARD)"
#define RECIPE_EMPTY_VALUE "NONE"
#endif

static const char *label(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return (int)index < recipes_lite_count ? recipes_lite[index].name : RECIPE_EMPTY_LABEL;
}
static int quick_current(const struct x70_menu_item *item)
{
    /* Keep a dial cursor only in live Q. The Fn and I.Q. choosers can reapply any recipe. */
    (void)item;
    return last_recipe;
}
static int allowed(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return (int)index < recipes_lite_count; }
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    const struct lite *r;
    int applied;
    if (!allowed(item, index)) return;
    r = &recipes_lite[index];
    recipes_lite_skipped = r->skipped;
    applied = apply_one(recmenu_fsim_table, XPP_SETP_FILM_SIM, r->film);
    applied += apply_one(recmenu_drange_table, XPP_SETP_DRANGE, r->dr);
    applied += apply_one(recmenu_nr_table, XPP_SETP_NR, r->nr);
    applied += apply_tone(recmenu_highlight_table, XPP_SETP_HIGHLIGHT, 0, r->highlight);
    applied += apply_tone(recmenu_shadow_table, XPP_SETP_SHADOW, 1, r->shadow);
#ifdef XPP_RECIPES_LITE_STOCK_FIELDS
    applied += apply_confirmed(recmenu_stillcolor_table, XPP_SETP_COLOR, r->stock_keys[STOCK_COLOR]);
    applied += apply_confirmed(recmenu_sharpness_table, XPP_SETP_SHARPNESS, r->stock_keys[STOCK_SHARPNESS]);
    applied += apply_white_balance(r->stock_keys);
#endif
    recipes_lite_applied = applied;
    if (applied > 0) last_recipe = (int)index;
}
/* The empty chooser identifies the recipe source without adding fake recipes. */
XPP_MENU_TEXT(recipes_lite_empty_help, RECIPE_EMPTY_LABEL);
XPP_MENU_TEXT(recipes_lite_empty_value, RECIPE_EMPTY_VALUE);
static unsigned int choice_resource(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return !recipes_lite_count && !index ? XPP_MENU_TEXT_WORD(recipes_lite_empty_help) : 0;
}
static unsigned int value_resource(const struct x70_menu_item *item)
{
    (void)item;
    return !recipes_lite_count ? XPP_MENU_TEXT_WORD(recipes_lite_empty_value) : 0;
}
static const struct x70_menu_choices choices = {
    .count = count, .label = label, .apply = apply, .allowed = allowed, .quick_current = quick_current,
};
X70_MENU_ITEM(recipes_lite_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(load_recipe),
#endif
    .parent = &ui_shooting_menu_node, .key = 0x68, .label = RECIPE_ROW_LABEL,
    .dynamic_choices = &choices, .choice_capacity = RECIPES_LITE_SLOTS,
    .choice_resource_fn = choice_resource, .value_resource_fn = value_resource,
};

static void publish_catalog(void)
{
    recipes_lite_count = loaded_count;
    if (x70_menu_refresh_choices(&recipes_lite_item) == 0) x70_menu_redraw();
    recipes_lite_state = 3;
}
/* Every 300 ms until done: list the folder, then read and decode each recipe file. */
static void tick(void)
{
    if (recipes_lite_state >= 2 || !FM_Cardio_ready()) return;
    if (job.state == FM_CARDIO_BUSY) return;
    if (!listed) {
        if (job.state == FM_CARDIO_DONE && job.op == FM_CARDIO_LIST) { listed = job.count; next = 0; job.state = FM_CARDIO_IDLE; }
        else if (job.state == FM_CARDIO_FAILED) { recipes_lite_state = 2; return; }
        else { (void)FM_Cardio_list(&job, FM_RecipeFolder_path(FM_RECIPE_RECIPES), "*.JSN", entries, RECIPES_LITE_SLOTS + 4); return; }
        if (!listed) { recipes_lite_state = 2; return; }
    }
    if (job.state == FM_CARDIO_DONE && job.op == FM_CARDIO_READ) {
        int length, upgraded = FM_RecipeUpgrade(text, job.length, text, sizeof text);
        if (upgraded == -16) return;
        if (upgraded > 0) job.length = upgraded;   /* a retry below reads the new text */
        length = upgraded < 0 ? upgraded :
            FM_RecipeDocument_read(X70_SETTINGS_PROCESSOR, text, job.length, FM_RECIPE_KNOWN_FIELDS, &parsed);
        if (length == -16) return;       /* Retry this file when the shared JSON parser is idle. */
        if (length > 0 && parsed.name[0] && loaded_count < RECIPES_LITE_SLOTS) {
            int result = decode(&recipes_lite[loaded_count], &parsed, length);
            if (result == -16) return;
            if (!result) ++loaded_count;
        }
        job.state = FM_CARDIO_IDLE;
        ++next;
    } else if (job.state == FM_CARDIO_FAILED) {
        job.state = FM_CARDIO_IDLE;
        ++next;
    }
    while (next < listed && (entries[next].attributes & 0x10)) ++next;      /* folders */
    if (next >= listed || loaded_count >= RECIPES_LITE_SLOTS) {
        recipes_lite_state = 2;
        if (x70_menu_post(publish_catalog) < 0) recipes_lite_state = 1;
        else (void)x70_timer_stop(&timer);
        return;
    }
    (void)FM_Cardio_read(&job, FM_RecipeFolder_path(FM_RECIPE_RECIPES), entries[next].name, text, sizeof text);
}
static void start(void) { recipes_lite_state = 1; (void)x70_timer_start(&timer, X70_TIMER_PERIODIC, 300, tick); }
X70_INIT_LATE(start);
#endif
