/* TONE EFFECTS on X-Processor Pro bodies (X100F 2.12, X-T20 2.11 and X-E3 1.32): the X70's VIGNETTE, HIGHLIGHT ROLLOFF,
 * MONOCHROMATIC COLOR and SPLIT
 * TONING (decomp/mods/tone-effects/tone_effects.c and lib/tone-effects, the X70 version) as
 * lib/still-passes/xpp's tone pass. lib/tone-effects is the X70's, byte for byte (its "xpp" body only compiles the same source
 * with core registers); this file is its X100F adapter (raster, working memory, settings, menus, recipes), kept thin so a
 * faster lib/tone-effects drops in as a file swap.
 *
 * As on the X70:
 *   - FILM EFFECTS > VIGNETTE (OFF / WEAK / MEDIUM / STRONG), HIGHLIGHT ROLLOFF (OFF / WEAK / STRONG) and SPLIT TONING >
 *     SHADOWS, SHADOW HUE, HIGHLIGHTS, HIGHLIGHT HUE, BALANCE, after DATE STAMP (the X70 page's keys 8, 9, 10). The rows
 *     are lib/menu dynamic item rows on menu-order's FILM EFFECTS pages (layout.c), so they take no entry.
 *   - On the X100F, MONOCHROMATIC COLOR on FILM EFFECTS after SPLIT TONING (x100f-monomove; was an I.Q. row), opening WARM / COOL (WC) and MAGENTA / GREEN (MG),
 *     -9..+9, applied only to a monochrome film: stock MONOCHROME and its filters (stored film 7..10) and ACROS and its
 *     filters (14..17), the X70's set (its stock 7..10 and built-in ACROS).
 *   - SETTINGS.JSN section "tone-effects", the X70's codec and keys ({"vignette", "rolloff", "wc", "mg", "shadow",
 *     "shadow_hue", "highlight", "highlight_hue", "balance"}, defaults omitted); recipes carry the X70's
 *     "monochromatic_color" and "tone_effects" texts (recipes/xpp, x70_tone_recipe_*).
 *   - Once per still, on the developed plane used for JPEG output, after COLOR CHROME and before CLARITY, grain, halation, mist, leaks,
 *     borders and the stamp (order 120, the X70's), on the window the encoder reads (so the vignette frames the saved
 *     picture), single-frame drive only (lib/still-passes/xpp skips it in CH/CL, as the X70 does). The aperture is the one the
 *     shooting display shows (osd record +0x1b2, F-number x 100; 0 = unknown, treated as wide open, as the X70).
 *   - The X-T20 and X-E3 use a separate monochromatic-color adapter for the I.Q. rows after FILM SIMULATION.
 *   - The X-E3 places seven Tone Effects choices after NOISE REDUCTION.
 *   - The X-Pro3 2.00 (XP4 target xpro3-200-xp4) has one I.Q. row, HIGHLIGHT ROLLOFF (xpro3/menu.inc, named by the
 *     target header's XPP_TONE_MENU_FILE), and no aperture readout (XPP_TONE_NO_APERTURE: VIGNETTE reads wide open).
 * Differences by body:
 *   - MONOCHROMATIC COLOR's FILM EFFECTS row is left out while a color film is selected (as the X70 hides it). Its WC and MG
 *     rows open a -9..+9 page (lib/menu dynamic pages, this mod's) instead of a value popup, because a popup holds at
 *     most XPP_MENU_VALUES (16) values. It is a dynamic row, so it takes no XPP_MENU_ENTRIES_MAX entry.
 *   - Memory: the per-photo tables are a buffer of the mod's own (pass.c). With every effect OFF the chain never reads
 *     the plane for it.
 *   - Time (rule 12): the rows run in the chain's 16-row strips (about 3000 pairs a row); lib/tone-effects' rows are
 *     the same bytes for any split into rows, so the chain's 100 ms slicing holds and the plane is byte-identical.
 *   - One core (no core-1 job).
 */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_still.h"
#include "pass.h"
#include "xpp_still_conversion.h"
#include "fm_raw_effects.h"
#ifdef XPP_STILL_RAW_CONVERSION
#include "fm_xpp_still_events.h"
#endif
#include "fm_live_view_looks.h"
#include "x70_json.h"
#include "xpp_settings.h"
#include "x70_tone_fx.h"
#include "x70_tone_recipe.h"
#include <string.h>

#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#define TONE_ICON(name) .icon_resource = FM_STOCK_ICON(name),
#else
#define TONE_ICON(name)
#endif

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

extern struct xpp_menu_list ui_shooting_menu_node;
#ifdef XPP_TONE_NO_APERTURE
static volatile unsigned char *volatile osd_record_state;   /* no aperture readout: the f-number reads as unknown */
#else
extern volatile unsigned char *volatile osd_record_state;   /* target offset: displayed F-number x 100 */
#endif

#define TONE_KEY 0x160                  /* unique among the mod rows; layout.c places the rows */
#ifndef XPP_TONE_OSD_F_NUMBER
#define XPP_TONE_OSD_F_NUMBER 0x1b2
#endif
#ifndef XPP_TONE_FILM_OFFSET
#define XPP_TONE_FILM_OFFSET 0x122u
#endif

/* ---- Settings (the X70's). ---- */

volatile int tone_vignette, tone_rolloff, tone_wc, tone_mg, tone_shadow, tone_highlight, tone_balance;
volatile int tone_shadow_hue = X70_TONE_DEFAULT_SHADOW_HUE, tone_highlight_hue = X70_TONE_DEFAULT_HIGHLIGHT_HUE;

static void current(struct x70_tone_settings *s)
{
    s->vignette = tone_vignette;
    s->rolloff = tone_rolloff;
    s->wc = tone_wc;
    s->mg = tone_mg;
    s->shadow = tone_shadow;
    s->shadow_hue = tone_shadow_hue;
    s->highlight = tone_highlight;
    s->highlight_hue = tone_highlight_hue;
    s->balance = tone_balance;
}

static void set(const struct x70_tone_settings *s)
{
    tone_vignette = s->vignette;
    tone_rolloff = s->rolloff;
    tone_wc = s->wc;
    tone_mg = s->mg;
    tone_shadow = s->shadow;
    tone_shadow_hue = s->shadow_hue;
    tone_highlight = s->highlight;
    tone_highlight_hue = s->highlight_hue;
    tone_balance = s->balance;
}

/* The camera's selected film byte. */
#if defined(XPP_TONE_FILM_ADDRESS) || defined(XPP_FILM_SIMS_BANK0)
static int monochrome(void)
{
#ifdef XPP_TONE_FILM_ADDRESS
    unsigned int film = *(volatile unsigned char *)XPP_TONE_FILM_ADDRESS;
#else
    unsigned int film = *(volatile unsigned char *)(XPP_FILM_SIMS_BANK0 + XPP_TONE_FILM_OFFSET);
#endif
    return (film >= 7 && film <= 10) || (film >= 14 && film <= 17);
}
#else
static int monochrome(void) { return 0; }
#endif

/* ---- Settings section "tone-effects" (the X70's codec). ---- */

static const char *const grade4[] = {"off", "weak", "medium", "strong"};
static const char *const grade3[] = {"off", "weak", "strong"};
static const char *const hue_names[X70_TONE_HUES] = {"red", "orange", "yellow", "green", "cyan", "blue", "purple",
                                                      "magenta"};
struct field {
    const char *key;
    volatile int *value;
    signed char low, high, fallback;
    const char *const *names;
};
static const struct field fields[] = {
    {"vignette", &tone_vignette, 0, 3, 0, grade4},
    {"rolloff", &tone_rolloff, 0, 2, 0, grade3},
    {"wc", &tone_wc, X70_TONE_MONO_MIN, X70_TONE_MONO_MAX, 0, 0},
    {"mg", &tone_mg, X70_TONE_MONO_MIN, X70_TONE_MONO_MAX, 0, 0},
    {"shadow", &tone_shadow, 0, 2, 0, grade3},
    {"shadow_hue", &tone_shadow_hue, 0, 7, X70_TONE_DEFAULT_SHADOW_HUE, hue_names},
    {"highlight", &tone_highlight, 0, 2, 0, grade3},
    {"highlight_hue", &tone_highlight_hue, 0, 7, X70_TONE_DEFAULT_HIGHLIGHT_HUE, hue_names},
    {"balance", &tone_balance, X70_TONE_BALANCE_MIN, X70_TONE_BALANCE_MAX, 0, 0},
};
#define FIELDS (sizeof fields / sizeof fields[0])
static char settings_buffer[208];

static int lookup(const char *word, const char *const *names, int count)
{
    int i;
    for (i = 0; i < count; ++i)
        if (!strcmp(word, names[i]))
            return i;
    return -1;
}

/* Validate everything, then publish: a bad section changes nothing. */
static int tone_decode(const char *text, int length)
{
    jsmntok_t tokens[2 * FIELDS + 1];
    struct x70_json json;
    int values[FIELDS], keys = 0, t;
    unsigned int i;
    char word[12];
    if (x70_json_parse(&json, text, length, tokens, 2 * FIELDS + 1) || tokens[0].type != JSMN_OBJECT)
        return -22;
    for (i = 0; i < FIELDS; ++i) {
        const struct field *f = &fields[i];
        values[i] = f->fallback;
        if ((t = x70_json_find(&json, 0, f->key)) < 0)
            continue;
        ++keys;
        if (f->names) {
            if (x70_json_string(&json, t, word, sizeof word) < 0 ||
                (values[i] = lookup(word, f->names, f->high + 1)) < 0)
                return -22;
        } else if (x70_json_integer(&json, t, &values[i]) || values[i] < f->low || values[i] > f->high) {
            return -22;
        }
    }
    if (keys != tokens[0].size)
        return -22;
    for (i = 0; i < FIELDS; ++i)
        *fields[i].value = values[i];
    FM_LiveViewLookChanged_emit();
    return 1;
}

static int tone_encode(struct x70_json_writer *w)
{
    unsigned int i;
    int first = 1;
    x70_json_text(w, "{");
    for (i = 0; i < FIELDS; ++i) {
        const struct field *f = &fields[i];
        int value = *f->value;
        if (value < f->low || value > f->high)
            return -1;
        if (value == f->fallback)
            continue;
        x70_json_text(w, first ? "\"" : ",\"");
        x70_json_text(w, f->key);
        x70_json_text(w, f->names ? "\":\"" : "\":");
        if (f->names) {
            x70_json_text(w, f->names[value]);
            x70_json_text(w, "\"");
        } else {
            x70_json_int(w, value);
        }
        first = 0;
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file tone_effects_settings =
    X70_SETTINGS_SECTION("tone-effects", tone_decode, tone_encode, settings_buffer, sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(tone_effects_settings);

/* ---- Recipes (x70_tone_recipe.h; recipes/xpp, weak there): one word. ---- */

int x70_tone_recipe_current(unsigned int *word)
{
    struct x70_tone_settings s;
    current(&s);
    *word = x70_tone_pack(&s);
    return 1;
}

/* UI task. persist saves the section; previews and restores pass 0. */
void x70_tone_recipe_apply(unsigned int word, int persist)
{
    struct x70_tone_settings s;
    if (!x70_tone_recipe_valid(word))
        return;
    x70_tone_unpack(word, &s);
    set(&s);
    FM_LiveViewLookChanged_emit();
    if (persist > 0)
        FM_NativeSettingsRequestSave(&tone_effects_settings, 0);
}

#ifdef XPP_STILL_RAW_CONVERSION
static void raw_request_changed(void) { FM_LiveViewLookChanged_emit(); }
FM_ON(FM_RawEffectsRequestChanged, raw_request_changed);
#endif

/* ---- Captured film and aperture. ---- */

bool FM_ToneReadShot(FM_StillOrigin origin, FM_ToneShot *shot)
{
    if (origin == FM_STILL_RAW_CONVERSION) {
#ifdef XPP_STILL_RAW_CONVERSION
        const struct FM_RawEffects *raw = FM_RawEffects_conversion(1);
        current(&shot->settings);
        if (raw)
            shot->settings = (struct x70_tone_settings){.vignette = raw->vignette, .rolloff = raw->rolloff};
        shot->mono = FM_Xt20Raw_monochrome();
        shot->f_number = 0;
        return true;
#else
        return false;
#endif
    }
    volatile unsigned char *record = osd_record_state;
    current(&shot->settings);
    shot->mono = monochrome();
    shot->f_number = record ? *(volatile unsigned short *)(record + XPP_TONE_OSD_F_NUMBER) : 0;
    return true;
}

int FM_Tone_liveSettings(struct x70_tone_settings *out, int *mono_out, unsigned int *key_out)
{
    struct x70_tone_settings s;
    current(&s);
    s.vignette = 0;
    int mono = monochrome();
    if (mono_out) *mono_out = mono;
    if (key_out) *key_out = 0;
    if (!x70_tone_active(&s, mono))
        return 0;
    if (out) *out = s;
    if (key_out)
        *key_out = x70_tone_pack(&s) | ((unsigned int)(mono != 0) << 31) | (1u << 30);
    return 1;
}

static void look_asked(const struct FM_LiveViewLookAsked *asked)
{
    *asked->has_tone = FM_Tone_liveSettings(asked->tone, asked->tone_mono, asked->tone_key);
}
FM_ON(FM_LiveViewLookAsked, look_asked);

#ifdef XPP_TONE_MENU_FILE
/* ---- Menus: the body's own rows (the target header names the file). ---- */
#include XPP_TONE_MENU_FILE
#else
/* ---- Menus (the X70's labels and values). ---- */

static const struct x70_setting_choice grade4_choices[] = {
    {"OFF", 0}, {"WEAK", 1}, {"MEDIUM", 2}, {"STRONG", 3}, {0, 0}
};
static const char *const grade4_labels[] = {"OFF", "WEAK", "MEDIUM", "STRONG"};
static const struct x70_setting_choice grade3_choices[] = {{"OFF", 0}, {"WEAK", 1}, {"STRONG", 2}, {0, 0}};
static const char *const grade3_labels[] = {"OFF", "WEAK", "STRONG"};
static const struct x70_setting_choice hue_choices[] = {
    {"RED", 0}, {"ORANGE", 1}, {"YELLOW", 2}, {"GREEN", 3}, {"CYAN", 4}, {"BLUE", 5}, {"PURPLE", 6},
    {"MAGENTA", 7}, {0, 0}
};
static const char *const hue_labels[] = {"RED", "ORANGE", "YELLOW", "GREEN", "CYAN", "BLUE", "PURPLE", "MAGENTA"};
static const struct x70_setting_choice balance_choices[] = {
    {"-2", -2}, {"-1", -1}, {"0", 0}, {"+1", 1}, {"+2", 2}, {0, 0}
};
static const char *const balance_labels[] = {"-2", "-1", "0", "+1", "+2"};
#ifndef XPP_TONE_NATIVE_MONO
static const char *const step_labels[19] = {"-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1", "0",
                                            "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9"};
#endif

/* A choice (UI task, the engine's store, once per change). The engine requests the save. */
void tone_effects_menu_changed(int value)
{
    (void)value;
    FM_LiveViewLookChanged_emit();
}

static void changed(int value) { tone_effects_menu_changed(value); }

#ifdef XPP_TONE_EFFECTS_AFTER_KEY
#define TONE_ANCHOR .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_TONE_EFFECTS_AFTER_KEY),
#else
#define TONE_ANCHOR
#endif
#define TONE_ROW(name, k, text, icon, variable, set_choices, labels) \
    X70_MENU_ITEM(name, VALUE) = { \
        .parent = &ui_shooting_menu_node, .key = TONE_KEY + (k), .label = text, \
        .file = &tone_effects_settings, .value = &variable, .choices = set_choices, .choice_labels = labels, \
        .changed = changed, TONE_ICON(icon) TONE_ANCHOR \
    }
/* FILM EFFECTS (layout.c's dynamic pages): VIGNETTE, HIGHLIGHT ROLLOFF, SPLIT TONING > its five rows. */
TONE_ROW(tone_vignette_item, 0, "VIGNETTE", vignette, tone_vignette, grade4_choices, grade4_labels);
TONE_ROW(tone_rolloff_item, 1, "HIGHLIGHT ROLLOFF", highlight_rolloff, tone_rolloff, grade3_choices, grade3_labels);
TONE_ROW(tone_shadow_item, 2, "SHADOWS", shadows, tone_shadow, grade3_choices, grade3_labels);
TONE_ROW(tone_shadow_hue_item, 3, "SHADOW HUE", shadow_hue, tone_shadow_hue, hue_choices, hue_labels);
TONE_ROW(tone_highlight_item, 4, "HIGHLIGHTS", highlights, tone_highlight, grade3_choices, grade3_labels);
TONE_ROW(tone_highlight_hue_item, 5, "HIGHLIGHT HUE", highlight_hue, tone_highlight_hue, hue_choices, hue_labels);
TONE_ROW(tone_balance_item, 6, "BALANCE", tone_balance, tone_balance, balance_choices, balance_labels);

#ifndef XPP_TONE_NATIVE_MONO
/* MONOCHROMATIC COLOR: the FILM EFFECTS row (after SPLIT TONING, layout.c) and this mod's two dynamic pages (lib/menu's seventh
 * owner): the WC / MG page and the -9..+9 page either row opens. */
enum { P_MONO, P_STEP, MONO_PAGES };
static unsigned int picking;            /* the WC / MG page's row the step page sets: 0 WC, 1 MG */
static const char *const mono_labels[2] = {"WARM / COOL (WC)", "MAGENTA / GREEN (MG)"};
static unsigned int page(unsigned int p) { return xpp_menu_dynamic_seventh_base() + p; }
static int mono_value(unsigned int row) { return row ? tone_mg : tone_wc; }

/* FILM EFFECTS' MONOCHROMATIC COLOR row (menu-order's fe_entries, after SPLIT TONING): shown only on a monochrome film,
 * its value as the menu shows it (OFF, or "WC+2 MG-1", the X70's text), and the page it opens. */
int tone_mono_visible(void) { return monochrome(); }
const char *tone_mono_value(void)
{
    static char text[] = "WC+0 MG+0";
    int wc = tone_wc, mg = tone_mg;
    if (!wc && !mg)
        return "OFF";
    text[2] = wc < 0 ? '-' : '+';
    text[3] = (char)('0' + (wc < 0 ? -wc : wc));
    text[7] = mg < 0 ? '-' : '+';
    text[8] = (char)('0' + (mg < 0 ? -mg : mg));
    return text;
}
int tone_mono_open(void) { return monochrome() ? XPP_MENU_DYN_OPEN(page(P_MONO)) : XPP_MENU_DYN_CONSUME; }

static unsigned int mono_count(void) { return 2; }
static const char *mono_label(unsigned int row) { return row < 2 ? mono_labels[row] : 0; }
static const char *mono_row_value(unsigned int row) { return row < 2 ? step_labels[mono_value(row) + 9] : 0; }
static const char *mono_title(void) { return "MONOCHROMATIC COLOR"; }
static int mono_activate(unsigned int row, unsigned int key)
{
    if (key == 4 || key == 9)
        return XPP_MENU_DYN_UP;
    if (row >= 2)
        return XPP_MENU_DYN_CONSUME;
    picking = row;
    return XPP_MENU_DYN_OPEN(page(P_STEP));
}
static unsigned int step_count(void) { return 19; }
static const char *step_label(unsigned int row) { return row < 19 ? step_labels[row] : 0; }
static const char *step_title(void) { return mono_labels[picking & 1]; }
static unsigned int step_initial(void) { return (unsigned int)(mono_value(picking & 1) + 9); }
/* MENU/OK or RIGHT stores the row's value (the X70's choice: the section saved) and goes back to the WC / MG page. */
static int step_activate(unsigned int row, unsigned int key)
{
    volatile int *value = picking & 1 ? &tone_mg : &tone_wc;
    if (key == 4 || key == 9)
        return XPP_MENU_DYN_UP;
    if (row >= 19)
        return XPP_MENU_DYN_CONSUME;
    if (*value != (int)row - 9 && x70_settings_loaded(&tone_effects_settings)) {
        *value = (int)row - 9;
        FM_LiveViewLookChanged_emit();
        FM_NativeSettingsRequestSave(&tone_effects_settings, 0);
    }
    xpp_menu_dynamic_refresh();
    return XPP_MENU_DYN_UP;
}
static const struct xpp_menu_dynamic mono_page = {
    .capacity = 2, .keys = 1u << 4 | 1u << 9, .count = mono_count, .label = mono_label, .value = mono_row_value,
    .title = mono_title, .activate = mono_activate,
};
static const struct xpp_menu_dynamic step_page = {
    .capacity = 19, .keys = 1u << 4 | 1u << 9, .count = step_count, .label = step_label, .title = step_title,
    .initial = step_initial, .activate = step_activate,
};
const struct xpp_menu_dynamic *const xpp_menu_dynamic_seventh_pages[MONO_PAGES] = {[P_MONO] = &mono_page,
                                                                                 [P_STEP] = &step_page};
const unsigned int xpp_menu_dynamic_seventh_page_count = MONO_PAGES;

#endif
#endif /* XPP_TONE_MENU_FILE */
