/* TONE EFFECTS on the X-Processor Pro (x100f-212): the X70's VIGNETTE, HIGHLIGHT ROLLOFF, MONOCHROMATIC COLOR and SPLIT
 * TONING (decomp/mods/tone-effects/tone_effects.c and lib/tone-effects, the X70 speed work: the
 * ARM pixel loop tone_run.S, two pairs a pass, core registers only) as lib/still-passes/xpp's tone pass. lib/tone-effects is
 * the X70's, byte for byte (its "xpp" body only compiles the same C with core registers); this file is its X100F adapter (raster, working memory, settings, menus, recipes), kept thin so a
 * faster lib/tone-effects drops in as a file swap.
 *
 * As on the X70:
 *   - FILM EFFECTS > VIGNETTE (OFF / WEAK / MEDIUM / STRONG), HIGHLIGHT ROLLOFF (OFF / WEAK / STRONG) and SPLIT TONING >
 *     SHADOWS, SHADOW HUE, HIGHLIGHTS, HIGHLIGHT HUE, BALANCE, after DATE STAMP (the X70 page's keys 8, 9, 10). The rows
 *     are lib/menu dynamic item rows on menu-order's FILM EFFECTS pages (layout.c), so they take no entry.
 *   - MONOCHROMATIC COLOR on FILM EFFECTS after SPLIT TONING (x100f-monomove; was an I.Q. row), opening WARM / COOL (WC) and MAGENTA / GREEN (MG),
 *     -9..+9, applied only to a monochrome film: stock MONOCHROME and its filters (stored film 7..10) and ACROS and its
 *     filters (14..17), the X70's set (its stock 7..10 and built-in ACROS).
 *   - SETTINGS.JSN section "tone-effects", the X70's codec and keys ({"vignette", "rolloff", "wc", "mg", "shadow",
 *     "shadow_hue", "highlight", "highlight_hue", "balance"}, defaults omitted); recipes carry the X70's
 *     "monochromatic_color" and "tone_effects" texts (recipes/xpp, x70_tone_recipe_*).
 *   - Once per still, on the main still's developed plane (the JPEG; RAW+JPEG's JPEG, never the RAF or its 1920
 *     preview: lib/still-passes/xpp's main-still rule), after COLOR CHROME and before CLARITY, grain, halation, mist, leaks,
 *     borders and the stamp (order 120, the X70's), on the window the encoder reads (so the vignette frames the saved
 *     picture), single-frame drive only (lib/still-passes/xpp skips it in CH/CL, as the X70 does). The aperture is the one the
 *     shooting display shows (osd record +0x1b2, F-number x 100; 0 = unknown, treated as wide open, as the X70).
 * Differences on this body:
 *   - MONOCHROMATIC COLOR's FILM EFFECTS row is left out while a color film is selected (as the X70 hides it). Its WC and MG
 *     rows open a -9..+9 page (lib/menu dynamic pages, this mod's) instead of a value popup, because a popup holds at
 *     most XPP_MENU_VALUES (16) values. It is a dynamic row, so it takes no XPP_MENU_ENTRIES_MAX entry.
 *   - Memory: the per-shot tables (struct x70_tone_tables, 11,552 bytes: the ARM loop's sums[]) are a buffer of
 *     the mod's own (../pass.c). With every effect OFF: no timer, no tick, and the chain never reads the plane for it.
 *   - Time (rule 12): the rows run in the chain's 16-row strips (about 3000 pairs a row); lib/tone-effects' rows are
 *     the same bytes for any split into rows, so the chain's 100 ms slicing holds and the plane is byte-identical.
 *   - One core (no core-1 job).
 */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_still.h"
#include "../pass.h"
#include "x70_json.h"
#include "xpp_settings.h"
#include "x70_tone_fx.h"
#include "x70_tone_recipe.h"
#include <string.h>
#include <stddef.h>

#pragma GCC target("general-regs-only")

/* lib/tone-effects' tone_run.S reads sums[] at a fixed offset (SUMS) in 16-byte entries. */
_Static_assert(offsetof(struct x70_tone_tables, sums) == 256 + 1024 + 2048 && sizeof(((struct x70_tone_tables *)0)->sums[0]) == 16,
               "tone_run.S's table layout");

extern struct xpp_menu_list ui_shooting_menu_node;
extern volatile unsigned char *volatile osd_record_state;   /* +0x1b2: the displayed F-number x 100 */

#define TONE_KEY 0x160                  /* unique among the mod rows; layout.c places the rows */
#define OSD_F_NUMBER 0x1b2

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

/* The camera's selected film (stored code, bank 0 +0x122; film-sims-x100f persist.c). */
#ifdef XPP_FILM_SIMS_BANK0
static int monochrome(void)
{
    unsigned int film = *(volatile unsigned char *)(XPP_FILM_SIMS_BANK0 + 0x122u);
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

/* Format marker "v": 2 = MG + is green (Fuji's sign). A section without it was saved with the old sign (+ magenta):
 * its mg is negated once on load and the section is saved back as v2. */
#define TONE_FORMAT 2
static int tone_migrated;
static void tone_save_migrated(void);

static void tone_loaded_on_ui(void)
{
    if (tone_migrated) {
        tone_migrated = 0;
        tone_save_migrated();
    }
}

/* Validate everything, then publish: a bad section changes nothing. */
static int tone_decode(const char *text, int length)
{
    jsmntok_t tokens[2 * FIELDS + 1];
    struct x70_json json;
    int values[FIELDS], keys = 0, t, migrate = 1;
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
    if ((t = x70_json_find(&json, 0, "v")) >= 0) {
        int v;
        if (x70_json_integer(&json, t, &v) || v < 1 || v > TONE_FORMAT)
            return -22;
        ++keys;
        migrate = v < TONE_FORMAT;
    }
    if (keys != tokens[0].size)
        return -22;
    /* Only a stored, nonzero MG needs the old sign flipped and saved back (x100f-u): a missing section is applied
     * as "{}" on every boot, and requesting a save there left one pending at every early switch-OFF, whose
     * POWER OFF flush held the ui task long enough to lose a quick ON (EVF switch cycles hung in a doze). */
    if (migrate) {
        int stored = 0;
        for (i = 0; i < FIELDS; ++i)
            if (fields[i].value == &tone_mg && x70_json_find(&json, 0, fields[i].key) >= 0 && values[i]) {
                values[i] = -values[i];
                stored = 1;
            }
        migrate = stored;
    }
    tone_migrated = migrate;
    for (i = 0; i < FIELDS; ++i)
        *fields[i].value = values[i];
    (void)x70_menu_post(tone_loaded_on_ui);  /* refused (queue full): shots skip the effects until a menu change */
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
    x70_json_text(w, first ? "\"v\":2}" : ",\"v\":2}");
    return w->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file tone_effects_settings =
    X70_SETTINGS_SECTION("tone-effects", tone_decode, tone_encode, settings_buffer, sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(tone_effects_settings);
static void tone_save_migrated(void) { FM_NativeSettingsRequestSave(&tone_effects_settings, 0); }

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
    if (persist > 0)
        FM_NativeSettingsRequestSave(&tone_effects_settings, 0);
}

/* ---- Captured film and aperture. ---- */

bool FM_ToneReadShot(FM_StillOrigin origin, FM_ToneShot *shot)
{
    if (origin == FM_STILL_RAW_CONVERSION)
        return false;
    volatile unsigned char *record = osd_record_state;
    current(&shot->settings);
    shot->mono = monochrome();
    shot->f_number = record ? *(volatile unsigned short *)(record + OSD_F_NUMBER) : 0;
    return true;
}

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
static const char *const step_labels[19] = {"-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1", "0",
                                            "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9"};

/* A choice (UI task, the engine's store, once per change): memory follows the settings. The engine requests the save. */
static void changed(int value)
{
    (void)value;
}

#define TONE_ROW(name, k, text, variable, set_choices, labels) \
    X70_MENU_ITEM(name, VALUE) = { \
        .parent = &ui_shooting_menu_node, .key = TONE_KEY + (k), .label = text, \
        .file = &tone_effects_settings, .value = &variable, .choices = set_choices, .choice_labels = labels, \
        .changed = changed, \
    }
/* FILM EFFECTS (layout.c's dynamic pages): VIGNETTE, HIGHLIGHT ROLLOFF, SPLIT TONING > its five rows. */
TONE_ROW(tone_vignette_item, 0, "VIGNETTE", tone_vignette, grade4_choices, grade4_labels);
TONE_ROW(tone_rolloff_item, 1, "HIGHLIGHT ROLLOFF", tone_rolloff, grade3_choices, grade3_labels);
TONE_ROW(tone_shadow_item, 2, "SHADOWS", tone_shadow, grade3_choices, grade3_labels);
TONE_ROW(tone_shadow_hue_item, 3, "SHADOW HUE", tone_shadow_hue, hue_choices, hue_labels);
TONE_ROW(tone_highlight_item, 4, "HIGHLIGHTS", tone_highlight, grade3_choices, grade3_labels);
TONE_ROW(tone_highlight_hue_item, 5, "HIGHLIGHT HUE", tone_highlight_hue, hue_choices, hue_labels);
TONE_ROW(tone_balance_item, 6, "BALANCE", tone_balance, balance_choices, balance_labels);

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
