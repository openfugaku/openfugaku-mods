/* RECIPES (XPP): the SD card catalog. On X-T20, read individual files in FUJIMOD\CSETTING
 * and FUJIMOD\RECIPES, and save new files in CSETTING. X100F uses FUJIMOD\RECIPES.JSN (the bundle:
 * a JSON array of {"file":"NAME.JSN","recipe":{X70 recipe}} entries, made on a Mac from the X70
 * card's FUJIMOD\RECIPES\*.JSN by make-recipes-bundle.command). Each recipe is decoded with
 * lib/settings' recipe codec after resolving the "xprocessor-pro" override layer, as the X70
 * resolves "x70". Marks (favorites, hidden, order) and the X70's C1-C7 pin map live in
 * FUJIMOD\SETTINGS.JSN in the X70's own sections, so a card keeps them for both cameras.
 *
 * The bundle is a lib/settings document (XPP_SETTINGS_BUNDLE):
 * lib/settings' own timer reads it and writes it with the same lib/cardio calls, the same idle gate
 * (REC, no menu, no capture, no RAW transfer) and the same one-job-at-a-time rule as SETTINGS.JSN,
 * the card I/O that is proven on the X100F (camera tests G, H, I). Its decode fills the catalog; its encode
 * writes the bundle back with one change applied (SAVE CHANGES, SAVE AS NEW, COPY, DELETE). Changed,
 * new and deleted entries carry "state" so the Mac script copies them back into the RECIPES folder.
 * Nothing here writes a settings bank or flash.
 *
 */
#include <string.h>
#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_recipe_codes.h"
#include "fm_recipe_document.h"
#include "fm_recipe_listing.h"
#include "fm_recipe_places.h"
#include "recipes_xpp.h"
#include "../upgrade.h"
#ifdef XPP_RECIPES_FILES
#include "fm_owner.h"
#include "fm_custom_setting_fields.generated.h"
#endif

#ifdef XPP_RECIPES_EDITOR
#include "../../lib/focal-editor-json/include/editor_recipe_json.h"
#include "live_edit.h"
#include "../../lib/recipe-store/include/fm_recipe_store.h"
#endif

#ifdef XPP_RECIPES_FULL
#ifdef XPP_RECIPES_FILES
#elif !defined(XPP_SETTINGS_BUNDLE)
#error recipes/xpp needs a per-file catalog or the settings bundle
#endif
#ifndef X70_SETTINGS_PROCESSOR
#define X70_SETTINGS_PROCESSOR "xprocessor-pro"
#endif

X70_SHARED struct rx_recipe rx_recipes[RX_MAX];
X70_SHARED volatile int rx_count, rx_state, rx_generation;
X70_SHARED volatile int rx_save_pending, rx_save_result;
X70_SHARED volatile int rx_parse_failures;            /* entries that did not decode (tests) */
/* Where the catalog came from: RX_SOURCE_* (menu text, tests). */
X70_SHARED volatile int rx_source;

static char text[RX_TEXT];                            /* one recipe's original text, NUL-terminated */
static char out[RX_TEXT];                             /* a saved recipe's new text */
static settings_recipe_t v, base;
static struct x70_timer timer;
X70_SHARED char rx_reload_file[13];      /* the loaded recipe's file across a card read */

extern struct x70_settings_file rx_marks_settings, rx_pins_settings;
/* Save request (UI task -> timer). */
static struct rx_recipe save_values;
static settings_recipe_t *save_import;
static unsigned int save_import_exposure;
static int save_kind, save_index;
#ifdef XPP_RECIPES_EDITOR
static int editor_save;                               /* the save under way is an editor's */
#endif
static const struct FM_EditorRecipe *save_look;       /* its look, not save_values; 0: name, lock or erase */
static char save_file[13], source_file[13];
#ifdef XPP_RECIPES_FILES
static int files_writable;
#else
extern struct x70_settings_file rx_bundle_settings;
#endif

int rx_find(const char *file)
{
    int i;
    for (i = 0; i < rx_count; ++i) if (!strcmp(rx_recipes[i].file, file)) return i;
    return -1;
}

/* ---- decode ---- */

static int dr_value(int dr)
{
    switch (dr) {
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100: return 100;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_200: return 200;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_400: return 400;
    case SETTINGS_RECIPE_DYNAMIC_RANGE_DR_AUTO: return 65535;
    default: return -1;
    }
}
/* The two AUTO priorities have no mode on these cameras. */
static int wb_offered(settings_recipe_white_balance_mode_t wb)
{
    return wb != SETTINGS_RECIPE_WHITE_BALANCE_MODE_UNSET && wb != SETTINGS_RECIPE_WHITE_BALANCE_MODE_AUTO_WHITE_PRIORITY &&
        wb != SETTINGS_RECIPE_WHITE_BALANCE_MODE_AUTO_AMBIENCE_PRIORITY;
}
static int whole_tenths(double value, int low, int high, int *out_value)
{
    int whole = x70_json_to_int(value);
    if (!x70_json_integral(value) || whole < low || whole > high) return 0;
    *out_value = whole * 10;
    return 1;
}
/* HIGHLIGHT/SHADOW: whole steps, or with tone-steps on the card multiples of 0.5 (tenths, so 1.5 -> 15).
 * Integer-only (no floating point in the mod build): 2v has v's bits with the exponent one higher. */
static double twice(double value)
{
    union { double d; unsigned long long u; } bits;
    unsigned int exponent;
    bits.d = value;
    exponent = (unsigned int)(bits.u >> 52) & 2047u;
    if (!exponent || exponent >= 2046u) return value;           /* zero, subnormal, huge, NaN: not a step */
    bits.u += 1ull << 52;
    return bits.d;
}
static double half_of(double value)
{
    union { double d; unsigned long long u; } bits;
    unsigned int exponent;
    bits.d = value;
    exponent = (unsigned int)(bits.u >> 52) & 2047u;
    if (exponent <= 1u || exponent == 2047u) return value;
    bits.u -= 1ull << 52;
    return bits.d;
}
static int tone_tenths(double value, int low, int high, int *out_value)
{
    double doubled;
    int halves;
    if (whole_tenths(value, low, high, out_value)) return 1;
    if (!RX_TONE_STEPS) return 0;
    doubled = twice(value);
    if (!x70_json_integral(doubled)) return 0;
    halves = x70_json_to_int(doubled);
    if (halves < 2 * low || halves > 2 * high) return 0;
    *out_value = halves * 5;
    return 1;
}
static double tone_json(int tenths)            /* 15 -> 1.5 */
{
    return tenths % 10 ? half_of(x70_json_from_int(tenths / 5)) : x70_json_from_int(tenths / 10);
}
#define SET(field, val) (r->value[field] = (val), r->present |= 1u << (field))

/* Keys the resolved document names: ISO and the AUTO presets apply only when named (their
 * schema defaults would reset the camera's own, as on the X70). Bit 0 iso, 1 + 3 * (n - 1) + part
 * for auto_iso<n> base / maximum / min_shutter_denominator, 10 exposure_compensation_thirds. */
static unsigned int named;
#ifdef XPP_RECIPES_PRESERVE_LITE
enum { NAMED_WB = 11, NAMED_KELVIN, NAMED_RED, NAMED_BLUE, NAMED_COLOR, NAMED_SHARPNESS };
#endif
static void find_named(const char *document, int length)
{
    /* Bit i of named describes paths[i] in the resolved document. */
    static const char *const paths[] = {
        "shooting.iso",
        "shooting.auto_iso.preset_1.base", "shooting.auto_iso.preset_1.maximum",
        "shooting.auto_iso.preset_1.min_shutter_denominator",
        "shooting.auto_iso.preset_2.base", "shooting.auto_iso.preset_2.maximum",
        "shooting.auto_iso.preset_2.min_shutter_denominator",
        "shooting.auto_iso.preset_3.base", "shooting.auto_iso.preset_3.maximum",
        "shooting.auto_iso.preset_3.min_shutter_denominator",
        "shooting.exposure_compensation",
#ifdef XPP_RECIPES_PRESERVE_LITE
        [NAMED_WB] = "white_balance.mode", [NAMED_KELVIN] = "white_balance.kelvin",
        [NAMED_RED] = "white_balance.shift_red", [NAMED_BLUE] = "white_balance.shift_blue",
        [NAMED_COLOR] = "color", [NAMED_SHARPNESS] = "sharpness",
#endif
    };
    enum { PATHS = sizeof paths / sizeof paths[0] };
    int status[PATHS], start[PATHS], size[PATHS], i;
    named = 0;
    if (x70_json_sections(document, length, paths, PATHS, status, start, size)) return;
    for (i = 0; i < PATHS; ++i)
        if (status[i] == 1) named |= 1u << i;
}
/* A recipe has one ISO setting (the X70's ISO RECIPE, isor.c; ): a fixed `iso` (a hint here: the
 * X100F's ISO dial owns it), or AUTO (`iso` -1..-3, the legacy preset form) up to a maximum: the preset's named
 * maximum, else that preset's stock default (AUTO1 800, AUTO2 1600, AUTO3 3200), rounded up to 800/1600/3200/6400,
 * with the preset's named slowest shutter (else none). Base is always 200. These are ISO RECIPE's values: no AUTO
 * slot is written (isor.c supplies them for AUTO3 through the stock getters). */
static int iso_maximum(int x) { return x <= 800 ? 800 : x <= 1600 ? 1600 : x <= 3200 ? 3200 : 6400; }
static void iso_view(struct rx_recipe *r, const settings_recipe_t *s)
{
    const int maximum[3] = {
        s->shooting.auto_iso.preset_1.maximum,
        s->shooting.auto_iso.preset_2.maximum,
        s->shooting.auto_iso.preset_3.maximum,
    };
    const int shutter[3] = {
        s->shooting.auto_iso.preset_1.min_shutter_denominator,
        s->shooting.auto_iso.preset_2.min_shutter_denominator,
        s->shooting.auto_iso.preset_3.min_shutter_denominator,
    };
    static const short defaults[3] = {800, 1600, 3200};
    int iso = FM_RecipeIso_value(s->shooting.iso);
    int preset, bit, i;
    r->iso = (short)(named & 1 ? iso : 0);
    r->iso_slot = 0;
    if (!(named & 1) || iso > -1 || iso < -3) return;
    preset = -iso;
    i = preset - 1;
    bit = 1 + 3 * (preset - 1);
    r->iso_slot = 3;                            /* ISO RECIPE answers as AUTO3 */
    r->value[RX_AUTO3_BASE] = 200;
    r->value[RX_AUTO3_MAX] = iso_maximum(named >> (bit + 1) & 1 ? maximum[i] : defaults[i]);
    r->present |= 1u << RX_AUTO3_BASE | 1u << RX_AUTO3_MAX;
    if ((named >> (bit + 2) & 1) && shutter[i] > 0) {
        r->value[RX_AUTO3_SHUTTER] = (200000 / shutter[i] + 1) / 2;   /* c3: 100000 / d */
        r->present |= 1u << RX_AUTO3_SHUTTER;
    }
}
#ifdef XPP_RECIPES_EDITOR
/* The editors write a LUT the card lacks as its hash. */
static unsigned int lut_of(const char *path)
{
    unsigned int hash = 0;
    if (strncmp(path, "hash:", 5)) return path[0] ? FM_EditorRecipe_hashName(path) : 0;
    for (path += 5; *path; ++path)
        hash = hash << 4 | (unsigned int)(*path <= '9' ? *path - '0' : (*path | 32) - 'a' + 10);
    return hash;
}
#endif
static void decode(struct rx_recipe *r, const settings_recipe_t *s)
{
    int x, skipped = 0;
    int wb = s->white_balance.mode, kelvin = s->white_balance.kelvin;
#ifdef XPP_RECIPES_PRESERVE_LITE
    if (!(named & 1u << NAMED_WB)) wb = 0;
    if (!(named & 1u << NAMED_KELVIN)) kelvin = 0;
#endif
    memset(r->value, 0, sizeof r->value);
    r->present = 0;
    r->grain_large = 0;
    memcpy(r->name, s->name, RX_NAME - 1);
    r->name[RX_NAME - 1] = 0;
    r->credited = s->source_url[0] && !s->based_on[0];
#ifdef XPP_RECIPES_FILES
    r->protected_file = s->protected;
    memcpy(r->author, s->author, sizeof r->author - 1);
    r->author[sizeof r->author - 1] = 0;
#endif
    if (s->film_simulation[0]) {
        x = rx_film_code(s->film_simulation);
        if (x > 0) SET(RX_FILM, x);
        else {
#ifdef XPP_RECIPES_CARD_FILMS
            if (FM_FilmFiles_pending) SET(RX_FILM, RX_FILM_MISSING);
#endif
            ++skipped;
        }
    }
    if ((x = dr_value(s->dynamic_range)) > 0) SET(RX_DR, x);
    if (wb > 0) {
        if (wb_offered((settings_recipe_white_balance_mode_t)wb)) {
            x = FM_RecipeCode_whiteBalance(wb - 1);
            SET(RX_WB, x);
            if (x == FM_RECIPE_CODE_KELVIN && kelvin) SET(RX_KELVIN, kelvin);
        } else ++skipped;
    }
#ifdef XPP_RECIPES_PRESERVE_LITE
    /* A legacy X-E3 recipe can omit these controls to retain the live settings. */
    if (!(named & 1u << NAMED_WB) && kelvin) SET(RX_KELVIN, kelvin);
    if (!(named & 1u << NAMED_WB) || (r->present & 1u << RX_WB)) {
        if (named & 1u << NAMED_RED) {
            if (s->white_balance.shift_red >= -9 && s->white_balance.shift_red <= 9)
                SET(RX_RED, s->white_balance.shift_red);
            else ++skipped;
        }
        if (named & 1u << NAMED_BLUE) {
            if (s->white_balance.shift_blue >= -9 && s->white_balance.shift_blue <= 9)
                SET(RX_BLUE, s->white_balance.shift_blue);
            else ++skipped;
        }
    }
#else
    if (s->white_balance.shift_red >= -9 && s->white_balance.shift_red <= 9) SET(RX_RED, s->white_balance.shift_red); else ++skipped;
    if (s->white_balance.shift_blue >= -9 && s->white_balance.shift_blue <= 9) SET(RX_BLUE, s->white_balance.shift_blue); else ++skipped;
#endif
    if (tone_tenths(s->highlight, -2, 4, &x)) SET(RX_HIGHLIGHT, x); else ++skipped;   /* half steps: tone-steps */
    if (tone_tenths(s->shadow, -2, 4, &x)) SET(RX_SHADOW, x); else ++skipped;
#ifdef XPP_RECIPES_PRESERVE_LITE
    if (named & 1u << NAMED_COLOR)
#endif
    {
        if (s->color >= -4 && s->color <= 4) SET(RX_COLOR, s->color * 10); else ++skipped;
    }
#ifdef XPP_RECIPES_PRESERVE_LITE
    if (named & 1u << NAMED_SHARPNESS)
#endif
    {
        if (s->sharpness >= -4 && s->sharpness <= 4) SET(RX_SHARPNESS, s->sharpness * 10); else ++skipped;
    }
    if (s->noise_reduction >= -4 && s->noise_reduction <= 4) SET(RX_NR, FM_RecipeCode_noiseReduction(s->noise_reduction)); else ++skipped;
    if (s->grain.roughness >= SETTINGS_RECIPE_GRAIN_ROUGHNESS_OFF && s->grain.roughness <= SETTINGS_RECIPE_GRAIN_ROUGHNESS_STRONG) {
        SET(RX_GRAIN, s->grain.roughness - SETTINGS_RECIPE_GRAIN_ROUGHNESS_OFF + 1);   /* 1 OFF, 2 WEAK, 3 STRONG */
        r->grain_large = s->grain.roughness != SETTINGS_RECIPE_GRAIN_ROUGHNESS_OFF && s->grain.size == SETTINGS_RECIPE_GRAIN_SIZE_LARGE;
        skipped += r->grain_large;    /* the camera's own GRAIN EFFECT has no size */
    }
    r->chrome_effect = s->color_chrome_effect >= SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF ?
        (signed char)(s->color_chrome_effect - SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF) : -1;
    /* MIST FILTER: an older recipe has no "mist" and is OFF (and black), as on the X70. */
    r->mist_type = (unsigned char)(s->mist.type >= SETTINGS_RECIPE_MIST_TYPE_BLACK ? s->mist.type - SETTINGS_RECIPE_MIST_TYPE_BLACK : 0);
    r->mist_grade = (unsigned char)(s->mist.grade >= SETTINGS_RECIPE_MIST_GRADE_OFF ? s->mist.grade - SETTINGS_RECIPE_MIST_GRADE_OFF : 0);
    skipped += r->mist_grade && !RX_MIST_MOD;
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    /* HALATION: a recipe without it is OFF (and WARM), as the X70 recalls a FROM CUSTOM SETTING default. */
    r->halo_strength = (unsigned char)(s->halation.strength >= SETTINGS_RECIPE_HALATION_STRENGTH_OFF ?
        s->halation.strength - SETTINGS_RECIPE_HALATION_STRENGTH_OFF : 0);
    r->halo_color = (unsigned char)(s->halation.color >= SETTINGS_RECIPE_HALATION_COLOR_WARM ?
        s->halation.color - SETTINGS_RECIPE_HALATION_COLOR_WARM : 0);
    skipped += r->halo_strength && !RX_HALO_MOD;
#endif
    /* Tone effects: v2 typed fields (vignette, highlight_rolloff, split_toning, monochromatic_color). */
    {
        struct x70_tone_settings t;
        x70_tone_unpack(X70_TONE_RECIPE_OFF, &t);
        if (s->vignette >= SETTINGS_RECIPE_VIGNETTE_OFF && s->vignette <= SETTINGS_RECIPE_VIGNETTE_STRONG)
            t.vignette = (int)(s->vignette - SETTINGS_RECIPE_VIGNETTE_OFF);
        if (s->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_OFF) t.rolloff = 0;
        else if (s->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_WEAK ||
                 s->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_MEDIUM) t.rolloff = 1;
        else if (s->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_STRONG) t.rolloff = 2;
        if (s->monochromatic_color.warm_cool >= X70_TONE_MONO_MIN && s->monochromatic_color.warm_cool <= X70_TONE_MONO_MAX)
            t.wc = s->monochromatic_color.warm_cool;
        if (s->monochromatic_color.magenta_green >= X70_TONE_MONO_MIN && s->monochromatic_color.magenta_green <= X70_TONE_MONO_MAX)
            t.mg = s->monochromatic_color.magenta_green;
        if (s->split_toning.shadows_strength >= SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_STRENGTH_OFF &&
            s->split_toning.shadows_strength <= SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_STRENGTH_STRONG)
            t.shadow = (int)(s->split_toning.shadows_strength - SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_STRENGTH_OFF);
        if (s->split_toning.shadows_color >= SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_COLOR_RED &&
            s->split_toning.shadows_color <= SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_COLOR_MAGENTA)
            t.shadow_hue = (int)(s->split_toning.shadows_color - SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_COLOR_RED);
        if (s->split_toning.highlights_strength >= SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_STRENGTH_OFF &&
            s->split_toning.highlights_strength <= SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_STRENGTH_STRONG)
            t.highlight = (int)(s->split_toning.highlights_strength - SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_STRENGTH_OFF);
        if (s->split_toning.highlights_color >= SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_COLOR_RED &&
            s->split_toning.highlights_color <= SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_COLOR_MAGENTA)
            t.highlight_hue = (int)(s->split_toning.highlights_color - SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_COLOR_RED);
        if (s->split_toning.balance >= X70_TONE_BALANCE_MIN && s->split_toning.balance <= X70_TONE_BALANCE_MAX)
            t.balance = s->split_toning.balance;
        r->tone = x70_tone_recipe_valid(x70_tone_pack(&t)) ? x70_tone_pack(&t) : X70_TONE_RECIPE_OFF;
        skipped += r->tone != X70_TONE_RECIPE_OFF && !RX_TONE_MOD;
    }
    r->chrome_blue = s->color_chrome_fx_blue >= SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF ?
        (signed char)(s->color_chrome_fx_blue - SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF) : -1;
    /* Named and not applied here: ISO and AUTO ISO (the X100F's ISO dial), exposure compensation
     * (its dial), and mods this body does not have. */
    iso_view(r, s);
    r->ev_present = (signed char)(named >> 10 & 1);
    r->ev_thirds = (signed char)(s->shooting.exposure_compensation < -15 ? -15 : s->shooting.exposure_compensation > 15 ? 15 : s->shooting.exposure_compensation);
    skipped += (r->iso > 0);
#ifndef XPP_RECIPES_FILES
    skipped += (s->clarity != 0) +
        (s->halation.strength > SETTINGS_RECIPE_HALATION_STRENGTH_OFF) +
        (s->d_range_priority > SETTINGS_RECIPE_D_RANGE_PRIORITY_OFF);
#endif
    r->skipped = (unsigned char)(skipped > 255 ? 255 : skipped);
#ifdef XPP_RECIPES_FILES
    for (unsigned int i = 0; i < FM_CUSTOM_VALUES; ++i)
        r->custom.value[i] = (signed char)fm_custom_value_read(s, i);
#endif
#ifdef XPP_RECIPES_EDITOR
    r->lut = 0;
    r->lut_amount = (unsigned char)(s->lut.amount > 0 && s->lut.amount <= 100 ? s->lut.amount : 100);
    if (s->lut.source == SETTINGS_RECIPE_LUT_SOURCE_SD) r->lut = lut_of(s->lut.path);
#endif
}
#undef SET

static int request_save(int index, int kind, const struct rx_recipe *values,
                        const settings_recipe_t *import_model, unsigned int exposure_presence);

/* RECEIVE BY SOUND (receive.c): the received recipe's file model into the
 * catalog and the save request. The name is the one receive.c chose (no
 * recipe on the card holds it). 0 when the save is queued; the XPP codes
 * (rx_request_save): -16 busy, -5 the card is not writable, -28 RECIPES
 * FULL, -22 refused. */
int rx_import_settings(const settings_recipe_t *s, const char *name, unsigned int exposure_presence)
{
    static struct rx_recipe values;
    unsigned int i;
    const unsigned int previous = named;
    memset(&values, 0, sizeof values);
    named = exposure_presence;
    decode(&values, s);
    named = previous;
    for (i = 0; i + 1u < sizeof values.name && name[i]; ++i) values.name[i] = name[i];
    values.name[i] = 0;
    return request_save(-1, RX_SAVE_NEW, &values, s, exposure_presence);
}

/* A recipe as the SD card holds it into `text`, as version 2: the length, -16
 * busy (call again with the same source) or another negative error. */
static int recipe_text(const char *source, int length)
{
    int n;
    if (length <= 0 || length >= RX_TEXT) return -22;
    memcpy(text, source, (unsigned int)length);
    text[length] = 0;
    n = FM_RecipeUpgrade(text, length, text, sizeof text);
    return n ? n : length;
}

/* A recipe's decode in three steps, each one unit of lib/settings' tick (XPP_SETTINGS_SLICE):
 * FM_RecipeDocument_resolve (the length, -16 busy, -22 not a recipe), its values checked into `v`
 * (0, -16, -22), and the catalog entry built from them. */
static int check_step(int n)
{
    int status = FM_RecipeDocument_decode(n, FM_RECIPE_ANY_FIELDS, &v);
    if (status) return status;
    return v.name[0] ? 0 : -22;
}
static void build_step(struct rx_recipe *r, int n)
{
    find_named(FM_RecipeDocument_text(), n);
    decode(r, &v);
}
/* 0 decoded, -16 the shared JSON workspace is busy (retry), -22 not a recipe. */
int rx_parse(struct rx_recipe *r, const char *document, int length)
{
    int n = FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, document, length), status;
    if (n < 0) return n;
    status = check_step(n);
    if (status) return status;
    build_step(r, n);
    return 0;
}

/* ---- import a document (RECEIVE BY SOUND and QR share one path) ---- */

static int import_name_taken(const char *name)
{
    int i;
    for (i = 0; i < rx_count; ++i)
        if (FM_RecipeName_equal(rx_recipes[i].name, name)) return 1;
    return 0;
}

static void import_append_number(char *name, unsigned int base_length, unsigned int number)
{
    char tail[12];
    unsigned int digits = 0, i;
    unsigned int value = number;
    do { tail[digits++] = (char)('0' + value % 10); value /= 10; }
    while (value && digits < sizeof tail - 2u);
    if (base_length + 1u + digits > RX_NAME - 1u) base_length = RX_NAME - 1u - digits;
    name[base_length] = ' ';
    for (i = 0; i < digits; ++i) name[base_length + 1u + i] = tail[digits - 1u - i];
    name[base_length + 1u + digits] = 0;
}

static int import_state;   /* 0 idle, 1 the save is queued, 2 it landed */
static int import_result;

/* Validate and enqueue an unchanged recipe document for saving, as RECIPES
 * saves a received recipe: the document parses into the file model here
 * and is saved through rx_import_settings under a name no recipe on the
 * card holds (" 2", " 3", ... up to 999). The save is asynchronous:
 * FM_Recipes_importPoll reports it. 0 started; -22 not a recipe document
 * (or no name in it); -5 no room (the save request's RECIPES FULL, -28,
 * and no free name both land here, as in card.c); other <0 from the card
 * op (-16 busy, -5 not writable). */
int FM_Recipes_importDocument(const char *text, int length)
{
    struct rx_recipe values;
    char name[RX_NAME];
    unsigned int base, suffix, mask;
    int rc;
    if (!text || length <= 0 || length >= RX_TEXT) return -22;
    rc = rx_parse(&values, text, length);
    if (rc < 0) return rc;
    if (!v.name[0]) return -22;
    mask = named;
    memcpy(name, v.name, sizeof name);
    name[sizeof name - 1] = 0;
    base = (unsigned int)strlen(name);
    for (suffix = 2; import_name_taken(name) && suffix < 1000u; ++suffix) {
        strcpy(name, v.name);
        import_append_number(name, base, suffix);
    }
    if (import_name_taken(name)) return -5;
    rc = rx_import_settings(&v, name, mask);
    if (rc == -28) return -5;
    if (rc < 0) return rc;
    import_state = 1;
    import_result = 0;
    return 0;
}

/* 1 while the document's save runs. With 0, *result is the save's result
 * (0, or a recipes error code). */
int FM_Recipes_importPoll(int *result)
{
    if (import_state == 1 && !rx_save_pending) {
        import_state = 2;
        import_result = rx_save_result > 0 ? 0 : rx_save_result < 0 ? rx_save_result : 0;
        if (import_result < 0) import_result = -5;
    }
    if (result) *result = import_result;
    return import_state == 1;
}

/* ---- encode ---- */

static int film_set(settings_recipe_t *s, int code)
{
    const char *name = rx_film_name(code);
    if (!name) return 0;
    strcpy(s->film_simulation, name);
    return 1;
}
/* The recipe's applied fields into s; fields it does not name keep s's values. */
static void encode(settings_recipe_t *s, const struct rx_recipe *r)
{
#ifdef XPP_RECIPES_FILES
    for (unsigned int i = 0; i < FM_CUSTOM_VALUES; ++i) {
        unsigned int id = fm_custom_value_formats[i].setting;
        if (id != FM_CUSTOM_COLOR_CHROME && id != FM_CUSTOM_MIST &&
            FM_CustomSetting_controlled(id))
            fm_custom_value_write(s, i, r->custom.value[i]);
    }
#endif
    if (r->present & 1u << RX_FILM) (void)film_set(s, r->value[RX_FILM]);
    if (r->present & 1u << RX_DR)
        s->dynamic_range = r->value[RX_DR] == 100 ? SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100 :
            r->value[RX_DR] == 200 ? SETTINGS_RECIPE_DYNAMIC_RANGE_DR_200 :
            r->value[RX_DR] == 400 ? SETTINGS_RECIPE_DYNAMIC_RANGE_DR_400 : SETTINGS_RECIPE_DYNAMIC_RANGE_DR_AUTO;
    if (r->present & 1u << RX_WB)
        s->white_balance.mode = (settings_recipe_white_balance_mode_t)(1 + FM_RecipeCode_whiteBalanceMode(r->value[RX_WB],
                                                                                              (int)s->white_balance.mode - 1));
    if (r->present & 1u << RX_KELVIN) s->white_balance.kelvin = r->value[RX_KELVIN];
    if (r->present & 1u << RX_RED) s->white_balance.shift_red = r->value[RX_RED];
    if (r->present & 1u << RX_BLUE) s->white_balance.shift_blue = r->value[RX_BLUE];
    if (r->present & 1u << RX_HIGHLIGHT) s->highlight = tone_json(r->value[RX_HIGHLIGHT]);
    if (r->present & 1u << RX_SHADOW) s->shadow = tone_json(r->value[RX_SHADOW]);
    if (r->present & 1u << RX_COLOR) s->color = r->value[RX_COLOR] / 10;
    if (r->present & 1u << RX_SHARPNESS) s->sharpness = r->value[RX_SHARPNESS] / 10;
    if (r->present & 1u << RX_NR)
        s->noise_reduction = FM_RecipeCode_noiseReductionSteps(r->value[RX_NR], s->noise_reduction);
    if ((r->present & 1u << RX_GRAIN) && r->value[RX_GRAIN] >= 1 && r->value[RX_GRAIN] <= 3) {
        s->grain.roughness = (settings_recipe_grain_roughness_t)(SETTINGS_RECIPE_GRAIN_ROUGHNESS_OFF + r->value[RX_GRAIN] - 1);
    }
    if (r->chrome_effect >= 0 && r->chrome_effect <= 2)
        s->color_chrome_effect = (settings_recipe_color_chrome_effect_t)(SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF + r->chrome_effect);
    if (r->chrome_blue >= 0 && r->chrome_blue <= 2)
        s->color_chrome_fx_blue = (settings_recipe_color_chrome_fx_blue_t)(SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF + r->chrome_blue);
    if (r->mist_type <= 2 && r->mist_grade <= 4
#ifdef XPP_RECIPES_FILES
        && FM_CustomSetting_controlled(FM_CUSTOM_MIST)
#endif
    ) {
        s->mist.type = (settings_recipe_mist_type_t)(SETTINGS_RECIPE_MIST_TYPE_BLACK + r->mist_type);
        s->mist.grade = (settings_recipe_mist_grade_t)(SETTINGS_RECIPE_MIST_GRADE_OFF + r->mist_grade);
    }
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    if (r->halo_strength <= 4 && r->halo_color <= 2) {
        s->halation.strength = (settings_recipe_halation_strength_t)(SETTINGS_RECIPE_HALATION_STRENGTH_OFF + r->halo_strength);
        s->halation.color = (settings_recipe_halation_color_t)(SETTINGS_RECIPE_HALATION_COLOR_WARM + r->halo_color);
    }
#endif
    if (r->tone != RX_TONE_UNNAMED && x70_tone_recipe_valid(r->tone)) {
        struct x70_tone_settings t;
        x70_tone_unpack(r->tone, &t);
        s->vignette = (settings_recipe_vignette_t)(SETTINGS_RECIPE_VIGNETTE_OFF + t.vignette);
        s->highlight_rolloff = t.rolloff == 0 ? SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_OFF :
            t.rolloff == 1 ? SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_WEAK : SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_STRONG;
        s->monochromatic_color.warm_cool = t.wc;
        s->monochromatic_color.magenta_green = t.mg;
        s->split_toning.shadows_strength = (settings_recipe_split_toning_shadows_strength_t)(SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_STRENGTH_OFF + t.shadow);
        s->split_toning.shadows_color = t.shadow > 0 && t.shadow_hue >= 0 && t.shadow_hue < X70_TONE_HUES ?
            (settings_recipe_split_toning_shadows_color_t)(SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_COLOR_RED + t.shadow_hue) :
            SETTINGS_RECIPE_SPLIT_TONING_SHADOWS_COLOR_NONE;
        s->split_toning.highlights_strength = (settings_recipe_split_toning_highlights_strength_t)(SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_STRENGTH_OFF + t.highlight);
        s->split_toning.highlights_color = t.highlight > 0 && t.highlight_hue >= 0 && t.highlight_hue < X70_TONE_HUES ?
            (settings_recipe_split_toning_highlights_color_t)(SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_COLOR_RED + t.highlight_hue) :
            SETTINGS_RECIPE_SPLIT_TONING_HIGHLIGHTS_COLOR_NONE;
        s->split_toning.balance = t.balance;
    }
#ifdef XPP_RECIPES_EDITOR
    /* The document's own spelling stays while it is the same LUT, or one this card lacks. */
    const unsigned int was = s->lut.source == SETTINGS_RECIPE_LUT_SOURCE_SD ? lut_of(s->lut.path) : 0;
    const char *const name = rx_lut_name(r->lut);
    if (r->lut != was && (name || !r->lut)) {
        memset(&s->lut, 0, sizeof s->lut);
        s->lut.source = name ? SETTINGS_RECIPE_LUT_SOURCE_SD : SETTINGS_RECIPE_LUT_SOURCE_NONE;
        for (unsigned int i = 0; name && name[i] && i + 1 < sizeof s->lut.path; ++i) s->lut.path[i] = name[i];
    }
    s->lut.amount = r->lut ? r->lut_amount : 100;
#endif
}
#ifdef XPP_RECIPES_EDITOR
void rx_to_settings(settings_recipe_t *s, const struct rx_recipe *r) { encode(s, r); }
void rx_from_settings(struct rx_recipe *r, const settings_recipe_t *s) { decode(r, s); }
#endif
static int emit_saved_layer(struct x70_json_writer *writer, void *context)
{
    x70_json_text(writer, context);
    return writer->error ? -28 : 0;
}

static int append_recipe_extension(void *context, const char *key, int key_length, int member_length)
{
    struct x70_json_writer *writer = context;
    if (json_settings_recipe_field(key, key_length)) return 0;
    if (writer->length > 1) x70_json_text(writer, ",");
    x70_json_raw(writer, key - 1, member_length);
    return writer->error ? -28 : 0;
}

/* Known keys are rebuilt against the same base as before. Opaque keys from
 * the original layer survive, including a key absent from the whole schema. */
static int write_recipe_layer(char *destination, const settings_recipe_t *inherited,
                              const char *source, int source_length, const char *path)
{
    struct x70_json_writer writer = X70_JSON_WRITER(destination, RX_TEXT - 1);
    if (json_emit_settings_recipe(&v, inherited, &writer) < 0) return -22;
    --writer.length;  /* Reopen the compact JSON object before appending members. */
    int status = x70_json_members(source, source_length, path, (int)strlen(path), append_recipe_extension, &writer);
    if (status) return status;
    x70_json_text(&writer, "}");
    return x70_json_finish(&writer);
}
static int replaces_recipe(int kind)
{
#ifdef XPP_RECIPES_FILES
    return kind == RX_SAVE_UPDATE || kind == RX_SAVE_RENAME || kind == RX_SAVE_PROTECTION;
#else
    return kind == RX_SAVE_UPDATE;
#endif
}

/* UPDATE: the source document with this processor's override layer rebuilt (other processors'
 * layers and every authored field kept, as the X70 saves). NEW: a plain document. COPY: the
 * original's fields, credits and all, with based_on naming it (the user's own copy). */
static int format(int kind, const char *source, int source_length, const char *based_on)
{
    static settings_recipe_t defaults;
    int n, status;
    json_defaults_settings_recipe(&defaults);
    if (kind == RX_SAVE_NEW) {
        struct x70_json_writer writer = X70_JSON_PRETTY_WRITER(out, RX_TEXT - 1);
        if (save_import) {
            /* The receive review shows the original document's values.
             * Keep them through the catalog's normal file transaction. */
            v = *save_import;
            /* Presence matters for exposure settings. Emit an explicitly
             * named value even when it equals the schema default. */
            int32_t *exposure[] = {
                (int32_t *)&defaults.shooting.iso,
                &defaults.shooting.auto_iso.preset_1.base,
                &defaults.shooting.auto_iso.preset_1.maximum,
                &defaults.shooting.auto_iso.preset_1.min_shutter_denominator,
                &defaults.shooting.auto_iso.preset_2.base,
                &defaults.shooting.auto_iso.preset_2.maximum,
                &defaults.shooting.auto_iso.preset_2.min_shutter_denominator,
                &defaults.shooting.auto_iso.preset_3.base,
                &defaults.shooting.auto_iso.preset_3.maximum,
                &defaults.shooting.auto_iso.preset_3.min_shutter_denominator,
                &defaults.shooting.exposure_compensation,
            };
            for (unsigned int i = 0; i < sizeof exposure / sizeof exposure[0]; ++i)
                if (save_import_exposure & 1u << i) *exposure[i] = INT32_MIN;
        } else {
            v = defaults;
#ifdef XPP_RECIPES_EDITOR
            if (save_look && !FM_EditorRecipe_toSettingsRecipe(save_look, &v, &rx_editor_lookup)) return -22;
#endif
#ifdef XPP_RECIPES_FILES
            if (FM_ownerName()[0]) {
                strcpy(v.author, FM_ownerName());
                strcpy(v.author_url, FM_ownerUrl());
            }
#endif
            if (!save_look) encode(&v, &save_values);
        }
        strcpy(v.name, save_values.name);
        if (json_emit_settings_recipe(&v, &defaults, &writer) < 0) return -22;
        return x70_json_finish(&writer);
    }
    n = FM_RecipeDocument_read(X70_SETTINGS_PROCESSOR, source, source_length, FM_RECIPE_ANY_FIELDS, &v);
    if (n < 0) return n;
#ifdef XPP_RECIPES_FILES
    if ((kind == RX_SAVE_UPDATE || kind == RX_SAVE_RENAME) && v.protected) return -22;
    if (kind == RX_SAVE_RENAME)
        return FM_RecipeDocument_setName(X70_SETTINGS_PROCESSOR, source, save_values.name, out, RX_TEXT - 1);
    if (kind == RX_SAVE_PROTECTION)
        return FM_RecipeDocument_setProtected(X70_SETTINGS_PROCESSOR, source, save_values.protected_file, out, RX_TEXT - 1);
#endif
#ifdef XPP_RECIPES_EDITOR
    if (save_look && !FM_EditorRecipe_updateSettingsRecipe(save_look, &v, &rx_editor_lookup)) return -22;
#endif
    if (!save_look) encode(&v, &save_values);
    if (kind == RX_SAVE_COPY) {
        if (strlen(based_on) >= sizeof v.based_on) return -22;
        strcpy(v.based_on, based_on);
#ifdef XPP_RECIPES_FILES
        v.protected = false;
#endif
        return write_recipe_layer(out, &defaults, FM_RecipeDocument_text(), n, "");
    }
    n = FM_RecipeDocument_inherited(X70_SETTINGS_PROCESSOR, source, source_length);
    if (n < 0) return n;
    status = FM_RecipeDocument_decode(n, FM_RECIPE_ANY_FIELDS, &base);
    if (status) return status;
    status = write_recipe_layer(FM_RecipeDocument_text(), &base, source, source_length, "overrides." X70_SETTINGS_PROCESSOR);
    if (status < 0) return status;
    return x70_json_edit(source, X70_SETTINGS_PROCESSOR, emit_saved_layer, FM_RecipeDocument_text(), out, RX_TEXT - 1);
}

/* A recipe file's name, upper-cased in place as this catalog compares them. */
static int file_name(char *name)
{
    if (!FM_RecipeFile_valid(name)) return 0;
    FM_RecipeFile_upper(name);
    return 1;
}

#ifndef XPP_RECIPES_FILES
/* ---- the bundle: FUJIMOD\RECIPES.JSN ---- */

static int space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
/* The end (exclusive) of the JSON value at t[i], within n; -1 when malformed or cut off. Strings,
 * objects and arrays are matched; a scalar ends at the next separator. */
static int value_end(const char *t, int i, int n)
{
    int depth = 0, quoted = 0, escaped = 0;
    for (; i < n; i++) {
        char c = t[i];
        if (quoted) {
            if (escaped) escaped = 0;
            else if (c == '\\') escaped = 1;
            else if (c == '"') { quoted = 0; if (!depth) return i + 1; }
            continue;
        }
        if (c == '"') quoted = 1;
        else if (c == '{' || c == '[') { if (++depth > 64) return -1; }
        else if (c == '}' || c == ']') { if (!depth) return i; if (!--depth) return i + 1; }
        else if (!depth && (c == ',' || space(c))) return i;
    }
    return depth || quoted ? -1 : i;
}

/* One bundle entry's members (spans into the text). */
struct entry { int start, end; char file[13]; int recipe, recipe_length, deleted, film, film_length; };
/* The entry at t[*pos] (after '[' or a ','): 1 found (e filled, *pos past it), 0 end of the array,
 * -1 malformed. An entry with a bad or missing file name has file[0] == 0. */
static int next_entry(const char *t, int n, int *pos, struct entry *e)
{
    int i = *pos, end, key, key_end, value, value_stop;
    while (i < n && (space(t[i]) || t[i] == ',')) i++;
    if (i >= n) return -1;
    if (t[i] == ']') return 0;
    if (t[i] != '{') return -1;
    end = value_end(t, i, n);
    if (end < 0) return -1;
    memset(e, 0, sizeof *e);
    e->start = i;
    e->end = end;
    e->recipe = -1;
    e->film = -1;
    for (i++; ;) {
        while (i < end && (space(t[i]) || t[i] == ',')) i++;
        if (i >= end || t[i] != '"') break;           /* '}' */
        key = i;
        key_end = value_end(t, i, end);
        if (key_end < 0) return -1;
        i = key_end;
        while (i < end && space(t[i])) i++;
        if (i >= end || t[i] != ':') return -1;
        i++;
        while (i < end && space(t[i])) i++;
        value = i;
        value_stop = value_end(t, i, end);
        if (value_stop <= value) return -1;
        i = value_stop;
#define KEY(s) (key_end - key - 2 == (int)sizeof s - 1 && !memcmp(t + key + 1, s, sizeof s - 1))
        if (KEY("file") && t[value] == '"' && value_stop - value - 2 <= 12) {
            memcpy(e->file, t + value + 1, (unsigned int)(value_stop - value - 2));
            e->file[value_stop - value - 2] = 0;
            if (!file_name(e->file)) e->file[0] = 0;
        } else if (KEY("recipe") && t[value] == '{') {
            e->recipe = value;
            e->recipe_length = value_stop - value;
        } else if (KEY("film") && t[value] == '{') {
            e->film = value;                            /* a card film (card-films), not a recipe */
            e->film_length = value_stop - value;
        } else if (KEY("state") && value_stop - value == 9 && !memcmp(t + value, "\"deleted\"", 9)) {
            e->deleted = 1;
        }
#undef KEY
    }
    *pos = end;
    return 1;
}
/* The array's first entry position, or -1 when the text is not an array. */
static int array_start(const char *t, int n)
{
    int i = 0;
    while (i < n && space(t[i])) i++;
    return i < n && t[i] == '[' ? i + 1 : -1;
}

/* lib/settings' decode of the whole bundle (on its timer, never during card I/O). "{}" is a missing
 * file. Every entry is checked by the recipe codec; a bad one is skipped (rx_parse_failures), a
 * deleted one is ignored. The work is spread over lib/settings' ticks, one step of one recipe per
 * call (resolve, check, build: rx_parse's three steps, each well under 1 ms): -16 ("busy", also the
 * JSON workspace's answer) makes lib/settings call again on its next tick with the same text, which
 * stays in place until this returns (the document is still READING). */
/* lib/film-storage x100f/bundled_films.c (weak; x100f): the bundle's {"file", "film"} entries are the SD card's FUJIMOD/FILMS files (make-recipes-bundle
 * puts them first, so recipes that name a card film resolve it). Each is handed over in place, one step per call
 * (-16: the same entry again), between begin and end, which publish them; without card-films they are skipped. */
extern void FM_FilmBundle_begin(void) __attribute__((weak));
extern void FM_FilmBundle_end(void) __attribute__((weak));
extern int FM_FilmBundle_entry(const char *file, const char *text, int length) __attribute__((weak));
X70_SHARED volatile int rx_film_entries;               /* card-film entries the last decode handed on (tests) */
enum { STEP_ENTRY, STEP_CHECK, STEP_BUILD };
static struct { const char *document; int length, pos, next, count, failures, step, resolved; unsigned int epoch; char file[13]; } decoding;
static int bundle_decode(const char *document, int length)
{
    struct entry e;
    int status, i, n;
    unsigned int now = FM_Cardio_mediaEpoch();
    if (decoding.document != document || decoding.length != length || decoding.epoch != now || decoding.pos <= 0) {
        decoding.document = document;
        decoding.length = length;
        decoding.epoch = now;
        decoding.count = decoding.failures = 0;
        decoding.step = STEP_ENTRY;
        if (rx_loaded >= 0 && rx_loaded < rx_count && !rx_reload_file[0]) strcpy(rx_reload_file, rx_recipes[rx_loaded].file);
        rx_state = RX_LOADING;
        rx_count = 0;
        rx_film_entries = 0;
        if (FM_FilmBundle_begin) FM_FilmBundle_begin();
        decoding.pos = array_start(document, length);
        if (decoding.pos < 0) {
            int j = 0;
            while (j < length && space(document[j])) j++;
            rx_source = j < length && document[j] == '{' ? RX_SOURCE_NO_BUNDLE : RX_SOURCE_BAD_BUNDLE;
            goto done;
        }
        rx_source = RX_SOURCE_BUNDLE;
    }
    while (decoding.count < RX_MAX) {
        struct rx_recipe *r = &rx_recipes[decoding.count];
        if (decoding.step == STEP_CHECK) {
            status = check_step(decoding.resolved);
            if (status == -16) return -16;
            if (status) { ++decoding.failures; decoding.step = STEP_ENTRY; decoding.pos = decoding.next; }
            else decoding.step = STEP_BUILD;
            return -16;                                 /* one step per call */
        }
        if (decoding.step == STEP_BUILD) {
            build_step(r, decoding.resolved);
            strcpy(r->file, decoding.file);
            r->valid = 1;
            r->favorite = r->hidden = 0;
            ++decoding.count;
            decoding.step = STEP_ENTRY;
            decoding.pos = decoding.next;
            return -16;
        }
        {
            int pos = decoding.pos;
            status = next_entry(document, length, &pos, &e);
            if (!status) break;
            if (status < 0) { ++decoding.failures; break; } /* cut off (oversized): keep what is whole */
            if (e.deleted) { decoding.pos = pos; continue; }
            if (e.film >= 0 && e.recipe < 0) {
                if (e.file[0] && FM_FilmBundle_entry) {
                    if (FM_FilmBundle_entry(e.file, document + e.film, e.film_length) == -16) return -16;
                    ++rx_film_entries;
                }
                decoding.pos = pos;
                return -16;                             /* one step per call */
            }
            if (!e.file[0] || e.recipe < 0 || e.recipe_length >= RX_TEXT) { ++decoding.failures; decoding.pos = pos; continue; }
            for (i = 0; i < decoding.count && strcmp(rx_recipes[i].file, e.file); ++i) {}
            if (i < decoding.count) { ++decoding.failures; decoding.pos = pos; continue; }
            n = recipe_text(document + e.recipe, e.recipe_length);
            if (n >= 0) n = FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, text, n);
            if (n == -16) return -16;                   /* workspace busy: this entry again */
            decoding.next = pos;
            if (n < 0) { ++decoding.failures; decoding.pos = pos; return -16; }
            decoding.resolved = n;
            strcpy(decoding.file, e.file);
            decoding.step = STEP_CHECK;
            return -16;
        }
    }
done:
    if (FM_FilmBundle_end) FM_FilmBundle_end();
    decoding.pos = 0;
    decoding.step = STEP_ENTRY;
    rx_parse_failures = decoding.failures;
    rx_count = decoding.count;
    rx_state = RX_READY;
    rx_marks_changed();
    ++rx_generation;
    (void)x70_menu_post(rx_catalog_ready);
    return rx_source == RX_SOURCE_BAD_BUNDLE ? -22 : decoding.count;
}

/* A file name the bundle text already holds (live or deleted). */
static int bundle_has(const char *t, int n, const char *file)
{
    struct entry e;
    int pos = array_start(t, n);
    if (pos < 0) return 0;
    while (next_entry(t, n, &pos, &e) > 0) if (!strcmp(e.file, file)) return 1;
    return 0;
}
/* Bundle bytes scanned per call of the save steps below (about 0.5 ms). */
#define COPY_BYTES 8192
/* The number of an XPPnnnnn.JSN name, or 0. */
static int xpp_number(const char *file)
{
    int k = 0, i;
    if (strlen(file) != 12 || strncmp(file, "XPP", 3) || strcmp(file + 8, ".JSN")) return 0;
    for (i = 3; i < 8; ++i) { if (file[i] < '0' || file[i] > '9') return 0; k = k * 10 + file[i] - '0'; }
    return k;
}
/* The smallest free XPPnnnnn number, found over several catalog ticks: the names in the catalog
 * and the bundle (live or deleted) below NAME_BITS are marked, COPY_BYTES of the bundle per tick
 * (the old search scanned the whole bundle once per candidate: 1.8 M instructions in one tick).
 * 1 done (save_file set), 0 more to scan, -28 none below NAME_BITS (free_name decides). */
#define NAME_BITS 512
static struct { const char *t; int n, pos; unsigned char used[NAME_BITS / 8]; } free_names;
static void mark_name(const char *file)
{
    int k = xpp_number(file);
    if (k > 0 && k < NAME_BITS) free_names.used[k >> 3] |= (unsigned char)(1u << (k & 7));
}
static int name_step(const char *t, int n)
{
    struct entry e;
    int i, start, status = 0;
    if (free_names.t != t || free_names.n != n) {
        free_names.t = t; free_names.n = n;
        memset(free_names.used, 0, sizeof free_names.used);
        for (i = 0; i < rx_count; ++i) mark_name(rx_recipes[i].file);
        free_names.pos = array_start(t, n);
    }
    start = free_names.pos;
    while (free_names.pos >= 0 && (status = next_entry(t, n, &free_names.pos, &e)) > 0) {
        if (e.file[0]) mark_name(e.file);
        if (free_names.pos - start >= COPY_BYTES) return 0;
    }
    free_names.t = 0;
    for (i = 1; i < NAME_BITS; ++i)
        if (!(free_names.used[i >> 3] >> (i & 7) & 1)) {
            unsigned int m = (unsigned int)i;
            int j;
            strcpy(save_file, "XPP00000.JSN");
            for (j = 7; j >= 3; --j) { save_file[j] = (char)('0' + m % 10); m /= 10; }
            return 1;
        }
    return -28;
}
/* A free 8.3 name: XPPnnnnn.JSN, never one in the catalog or the bundle. */
static int free_name(char *file, const char *t, int n)
{
    int k, i;
    for (k = 1; k < 100000; ++k) {
        unsigned int m = (unsigned int)k;
        strcpy(file, "XPP00000.JSN");
        for (i = 7; i >= 3; --i) { file[i] = (char)('0' + m % 10); m /= 10; }
        if (rx_find(file) < 0 && !bundle_has(t, n, file)) return 1;
    }
    return 0;
}
static void emit_entry(struct x70_json_writer *w, const char *file, const char *state, const char *recipe, int length)
{
    x70_json_text(w, "{\"file\":\"");
    x70_json_text(w, file);
    x70_json_text(w, "\",\"state\":\"");
    x70_json_text(w, state);
    if (recipe) {
        x70_json_text(w, "\",\"recipe\":");
        x70_json_raw(w, recipe, length);
        x70_json_text(w, "}");
    } else x70_json_text(w, "\"}");
}
/* lib/settings' encode of the whole bundle: the card's text with the one pending change applied
 * (the entry rewritten, a tombstone, or a new entry at the end); every other byte as read.
 * Several calls (x100f-212 CONTRACTS.md violation 7: all run in stock's software-timer dispatcher),
 * each -16 sending lib/settings to its next tick: the source entry is found (COPY_BYTES of the
 * bundle per call), the recipe is resolved and formatted into `out` (one call), then the bundle is
 * copied around it, COPY_BYTES per call, into a writer kept across the calls (lib/settings hands
 * each call a fresh writer on the same buffer; the last call returns the finished one in it).
 * `formatted` is that recipe's length, -1 before. */
static int formatted = -1;
static struct { const char *t; int n, pos, found, length; } source_scan;
static struct { const char *t; int n, pos, first, done, active; struct x70_json_writer w; } copy;
static void encode_reset(void) { formatted = -1; source_scan.t = 0; copy.active = 0; free_names.t = 0; }
static int bundle_encode(struct x70_json_writer *w)
{
    struct entry e;
    const char *t;
    int n, status = 0, length = 0, start;
    if (!rx_save_pending) return -22;
    t = x70_settings_text(&rx_bundle_settings, &n);
    if (!t) return -5;
    if (save_kind != RX_DELETE && formatted >= 0) length = formatted;
    else if (save_kind != RX_DELETE) {
        if (save_kind != RX_SAVE_NEW) {
            if (source_scan.t != t || source_scan.n != n) {
                source_scan.t = t; source_scan.n = n; source_scan.found = 0;
                source_scan.pos = array_start(t, n);
            }
            if (!source_scan.found) {
                start = source_scan.pos;
                while (source_scan.pos >= 0 && source_scan.pos - start < COPY_BYTES &&
                       (status = next_entry(t, n, &source_scan.pos, &e)) > 0)
                    if (!e.deleted && !strcmp(e.file, source_file) && e.recipe >= 0 && e.recipe_length < RX_TEXT) {
                        source_scan.length = recipe_text(t + e.recipe, e.recipe_length);
                        if (source_scan.length < 0) {
                            source_scan.t = 0;                                   /* find it again */
                            return source_scan.length;
                        }
                        source_scan.found = 1;
                        break;
                    }
                if (!source_scan.found && source_scan.pos >= 0 && status > 0) return -16;   /* more of the bundle */
                if (!source_scan.found) { source_scan.t = 0; return -2; }              /* not in the bundle any more */
                return -16;                                                          /* format it on the next tick */
            }
        }
        length = format(save_kind, save_kind != RX_SAVE_NEW ? text : 0, save_kind != RX_SAVE_NEW ? source_scan.length : 0,
                        save_kind == RX_SAVE_COPY ? source_file : 0);
        source_scan.t = 0;
        if (length == -16) return -16;
        if (length <= 0 || length >= RX_TEXT) return length < 0 ? length : -28;
        formatted = length;
        return -16;                             /* the bundle around it on the next tick */
    }
    if (!copy.active || copy.t != t || copy.n != n) {
        copy.w = *w; copy.t = t; copy.n = n; copy.first = 1; copy.done = 0; copy.active = 1;
        x70_json_text(&copy.w, "[");
        copy.pos = array_start(t, n);
    }
    start = copy.pos;
    while (copy.pos >= 0 && (status = next_entry(t, n, &copy.pos, &e)) > 0) {
        if (!copy.first) x70_json_text(&copy.w, ",\n");
        copy.first = 0;
        if (!copy.done && !e.deleted && !strcmp(e.file, save_file) && (save_kind == RX_SAVE_UPDATE || save_kind == RX_DELETE)) {
            emit_entry(&copy.w, save_file, save_kind == RX_DELETE ? "deleted" : "changed", save_kind == RX_DELETE ? 0 : out, length);
            copy.done = 1;
        } else x70_json_raw(&copy.w, t + e.start, e.end - e.start);
        if (copy.pos - start >= COPY_BYTES) return -16;   /* the rest on the next tick */
    }
    if (save_kind == RX_SAVE_NEW || save_kind == RX_SAVE_COPY) {
        if (!copy.first) x70_json_text(&copy.w, ",\n");
        emit_entry(&copy.w, save_file, "new", out, length);
        copy.done = 1;
    }
    x70_json_text(&copy.w, "]\n");
    copy.active = 0;
    *w = copy.w;
    if (!copy.done) return -2;
    return w->error ? -28 : 0;
}
static char bundle_buffer[4];                         /* unused: the whole text is lib/settings' */
X70_SHARED struct x70_settings_file rx_bundle_settings = {
    .section="recipe_bundle",.filename="RECIPES.JSN",.decode=bundle_decode,.encode=bundle_encode,
    .buffer=bundle_buffer,.buffer_size=sizeof bundle_buffer,
};
#endif

X70_SHARED volatile int rx_deleted_index = -1;   /* the catalog index a DELETE removed (ui task adjusts) */
/* DELETE: the user's own recipe (originals are hidden instead, as on the X70). */
int rx_request_delete(int index)
{
    if (rx_save_pending || rx_state != RX_READY) return -16;
#ifdef XPP_RECIPES_FILES
    if (!files_writable) return -5;
    if (rx_save_result) return -16;
#else
    if (rx_source != RX_SOURCE_BUNDLE) return -16;
#endif
    if (index < 0 || index >= rx_count || rx_recipes[index].credited) return -22;
#ifdef XPP_RECIPES_FILES
    if (rx_recipes[index].protected_file) return -22;
#endif
    save_kind = RX_DELETE;
#ifndef XPP_RECIPES_FILES
    encode_reset();
#endif
    save_index = index;
    rx_save_result = 0;
    rx_save_pending = 1;
    return 0;
}
static int request_save(int index, int kind, const struct rx_recipe *values,
                        const settings_recipe_t *import_model, unsigned int exposure_presence)
{
    if (rx_save_pending || rx_state != RX_READY) return -16;
#ifdef XPP_RECIPES_FILES
    if (!files_writable) return -5;
    if (rx_save_result) return -16;
#endif
    if (kind != RX_SAVE_NEW && (index < 0 || index >= rx_count)) return -22;
#ifdef XPP_RECIPES_FILES
    if ((kind == RX_SAVE_UPDATE || kind == RX_SAVE_RENAME) && rx_recipes[index].protected_file) return -22;
#endif
    if (!replaces_recipe(kind) && rx_count >= RX_MAX) return -28;      /* RECIPES FULL */
    if (import_model) {
        save_import = x70_malloc(sizeof *save_import);
        if (!save_import) return -12;
        *save_import = *import_model;
        save_import_exposure = exposure_presence;
    }
    save_values = *values;
#ifndef XPP_RECIPES_FILES
    encode_reset();
#endif
    save_kind = kind;
    save_index = index;
    rx_save_result = 0;
    rx_save_pending = 1;
    return 0;
}

int rx_request_save(int index, int kind, const struct rx_recipe *values)
{
    return request_save(index, kind, values, 0, 0);
}

static int set_put_file(int which, const char *file, int on);
static int pins_forget(const char *file);
#ifdef XPP_RECIPES_FILES
static int files_notice;
static void notify_catalog(void) { files_notice = x70_menu_post(rx_catalog_ready) < 0; }
#else
static void notify_catalog(void) { (void)x70_menu_post(rx_catalog_ready); }
#endif
#ifdef XPP_RECIPES_EDITOR
static void editor_saved(int result);
#endif
static void saved(int result)
{
#ifdef XPP_RECIPES_EDITOR
    if (editor_save) {
        /* The editor's own: RECIPES' menu does not select or report it. */
        editor_save = 0;
        save_look = 0;
        editor_saved(result);
        result = 0;
    }
#endif
#ifndef XPP_RECIPES_FILES
    encode_reset();
#endif
    if (save_import) {
        x70_free(save_import);
        save_import = 0;
    }
    rx_save_result = result;
    rx_save_pending = 0;
    ++rx_generation;
    notify_catalog();
}
/* Update the catalog only after the SD card operation completes. */
static void commit_save(void)
{
    struct rx_recipe *r;
    if (save_kind == RX_DELETE) {
        (void)set_put_file(0, save_file, 0);
        (void)set_put_file(1, save_file, 0);
        (void)set_put_file(2, save_file, 0);
        if (pins_forget(save_file)) FM_NativeSettingsRequestSave(&rx_pins_settings, 0);
        FM_NativeSettingsRequestSave(&rx_marks_settings, 0);
        if (save_index < rx_count && !strcmp(rx_recipes[save_index].file, save_file)) {
            memmove(&rx_recipes[save_index], &rx_recipes[save_index + 1],
                    (unsigned int)(rx_count - save_index - 1) * sizeof rx_recipes[0]);
            --rx_count;
        }
        rx_deleted_index = save_index;
        rx_save_result = RX_DELETED;
        return;
    }
    if (replaces_recipe(save_kind)) {
        r = &rx_recipes[save_index];
#ifdef XPP_RECIPES_FILES
        save_values.valid = r->valid;
        save_values.favorite = r->favorite;
        save_values.hidden = r->hidden;
        strcpy(save_values.file, r->file);
        *r = save_values;
#else
        r->present = save_values.present;
        memcpy(r->value, save_values.value, sizeof r->value);
        r->chrome_effect = save_values.chrome_effect;
        r->chrome_blue = save_values.chrome_blue;
        r->mist_type = save_values.mist_type;
        r->mist_grade = save_values.mist_grade;
        r->tone = save_values.tone;
        r->halo_strength = save_values.halo_strength;
        r->halo_color = save_values.halo_color;
        r->skipped = 0;
#endif
        rx_save_result = save_index + 1;
        return;
    }
    if (rx_count >= RX_MAX) { rx_save_result = -28; return; }
    r = &rx_recipes[rx_count];
    *r = save_values;
    strcpy(r->file, save_file);
    r->valid = 1;
    r->credited = 0;                    /* NEW and COPY entries are the user's own */
    r->favorite = r->hidden = 0;
    rx_save_result = ++rx_count;        /* index + 1 */
    rx_marks_changed();
}

static unsigned int epoch;
static void loaded_track(void);
#ifdef XPP_RECIPES_FILES
#include "continuation.h"
/* The catalog is built one folder at a time, then published at once.
 * Keep both directory listings for new-name collision checks, including
 * files that did not decode. CSETTING takes precedence over RECIPES. */
enum { FILE_LIST, FILE_READ, FILE_READ_WAIT,
       FILE_BUILD, FILE_READY, FILE_SOURCE_WAIT,
       FILE_FORMAT, FILE_WRITE_WAIT, FILE_DELETE_WAIT };
static X70_SHARED struct FM_CardioEntry entries[FM_RECIPE_FOLDERS][RX_MAX + 1];
static X70_SHARED struct FM_CardioJob file_job;
static struct FM_RecipeListing listing = {&file_job, entries[0], RX_MAX + 1, "*.*", 0, false};
int FM_Recipes_ownsJob(const struct FM_CardioJob *job)
{
    return job==&file_job;
}
/* The aligned buffer holds a recipe and the NUL terminator. No stock heap
 * blocks are held by the catalog. */
static char file_io[(RX_TEXT + 63) & ~63]
    __attribute__((aligned(64))) X70_DATA_REGION_ZERO(recipes_file_io);
static struct rx_recipe written;
#ifdef XPP_RECIPES_EDITOR
static unsigned int protection(const struct rx_recipe *r)
{
    return (r->protected_file ? FM_ED_LOCKED : 0u) | (r->credited ? FM_ED_ORIGINAL : 0u);
}
static struct FM_EditorRecipe written_look;             /* as the editor packs it; size 0: it cannot */
#endif
static int file_step, file_entry, file_count, file_resolved;
/* The replaced file's length on the SD card, and its text's as version 2. */
static int file_length, source_length;
static int file_failures;
static int list_count[FM_RECIPE_FOLDERS];
extern volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;
static void files_forget_settings(void);

static const struct FM_CardioEntry *listed_file(int folder, const char *name)
{
    int i;
    for (i = 0; i < list_count[folder]; ++i)
        if (!strcmp(entries[folder][i].name, name)) return &entries[folder][i];
    return 0;
}

static int custom_file(const char *name)
{
    const struct FM_CardioEntry *entry = listed_file(FM_RECIPE_CSETTING, name);
    return entry && !(entry->attributes & 0x10);
}

static int file_origin(const char *name)
{
    if (custom_file(name)) return FM_RECIPE_CSETTING;
    return listed_file(FM_RECIPE_RECIPES, name) ? FM_RECIPE_RECIPES : FM_RECIPE_CSETTING;
}

const char *FM_Recipes_savedFolder(const char *file)
{
    return FM_RecipeFolder_path(file_origin(file));
}

int rx_recipe_slug_name(const char *name, char out[13], int (*exists)(const char *))
{
    char stem[9];
    int len = 0;
    const unsigned char *p = (const unsigned char *)(name ? name : "");
    unsigned int n;

    while (*p && len < 8) {
        unsigned char c = *p++;
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - ('a' - 'A'));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            stem[len++] = (char)c;
    }
    stem[len] = 0;

    if (!len) {
        strcpy(stem, "RECIPE");
        len = 6;
        for (n = 1; n <= 99; ++n) {
            out[0] = 0;
            memcpy(out, stem, (size_t)len);
            out[len] = (char)('0' + n / 10);
            out[len + 1] = (char)('0' + n % 10);
            strcpy(out + len + 2, ".JSN");
            if (!exists || !exists(out)) return 0;
        }
        return -28;
    }

    memcpy(out, stem, (size_t)len);
    strcpy(out + len, ".JSN");
    if (!exists || !exists(out)) return 0;

    for (n = 1; n <= 99; ++n) {
        int digits = n >= 10 ? 2 : 1;
        int keep = len;
        if (keep + digits > 8) keep = 8 - digits;
        memcpy(out, stem, (size_t)keep);
        if (digits == 2) {
            out[keep] = (char)('0' + n / 10);
            out[keep + 1] = (char)('0' + n % 10);
        } else {
            out[keep] = (char)('0' + n);
        }
        strcpy(out + keep + digits, ".JSN");
        if (!exists || !exists(out)) return 0;
    }
    return -28;
}

static int file_name_taken(const char *name)
{
    return rx_find(name) >= 0 || listed_file(FM_RECIPE_CSETTING, name) ||
           listed_file(FM_RECIPE_RECIPES, name);
}

static int files_new_name(void)
{
    return rx_recipe_slug_name(save_values.name, save_file, file_name_taken);
}

#ifdef XPP_RECIPES_EDITOR
enum { EDITOR_IDLE, EDITOR_SAVING, EDITOR_SLOT };
static struct { uint8_t phase, tries; char file[13]; } editor;
#endif
/* A batch keeps the card between reads: only in REC, where the gate below ends it. */
static void files_batch(void)
{
#ifdef XPP_CARDIO_BATCH
    if (ui_mode == 3) FM_Cardio_beginBatch(&file_job);
#endif
}

static void files_reset(void)
{
#ifdef XPP_RECIPES_EDITOR
    /* The list is about to change: an editor's save must not land on another recipe. */
    if (editor_save) { editor_save = 0; save_look = 0; rx_save_pending = 0; }
    editor.phase = EDITOR_IDLE;
    FM_RecipeStore_clear();
#endif
#ifdef XPP_CARDIO_BATCH
    FM_Cardio_endBatch(&file_job);
#endif
    file_step = FILE_LIST;
    file_entry = file_count = file_failures = 0;
    listing.entries = entries[FM_RECIPE_CSETTING];
    FM_RecipeListing_restart(&listing);
    memset(list_count, 0, sizeof list_count);
    files_writable = 1;
}

static void files_ready(void)
{
#ifdef XPP_CARDIO_BATCH
    FM_Cardio_endBatch(&file_job);
#endif
    rx_parse_failures = file_failures;
    rx_count = file_count;
    rx_source = files_writable ? RX_SOURCE_FILES : RX_SOURCE_READ_FAILED;
    rx_marks_changed();
    rx_state = RX_READY;
    file_step = FILE_READY;
    ++rx_generation;
    notify_catalog();
}

static void files_next(int failed)
{
    file_failures += failed;
    ++file_entry;
    file_step = FILE_READ;
}

static void files_scan(void)
{
    const int folder = listing.folder;
    const struct FM_CardioEntry *entry = &entries[folder][file_entry];
    int i;
    switch (file_step) {
    case FILE_LIST: {
        enum FM_RecipeListed listed = FM_RecipeListing_poll(&listing);
        if (listed == FM_RECIPE_LISTING || listed == FM_RECIPE_LISTING_REFUSED) return;
        if (!FM_RecipeListing_whole(&listing)) files_writable = 0;
        list_count[folder] = listed == FM_RECIPE_LISTED ? file_job.count : 0;
        for (i = 0; i < list_count[folder]; ++i) FM_RecipeFile_upper(entries[folder][i].name);
        file_entry = 0;
        file_step = FILE_READ;
        return;
    }
    case FILE_READ_WAIT: {
        if (file_job.state != FM_CARDIO_DONE || (unsigned int)file_job.length != entry->bytes) {
            files_next(1);
            return;
        }
        file_resolved = recipe_text(file_io, file_job.length);
        if (file_resolved >= 0) file_resolved = FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, text, file_resolved);
        int checked = file_resolved < 0 ? file_resolved : check_step(file_resolved);
        if (checked == -16) return;
        if (checked < 0) {
            files_next(1);
            return;
        }
        file_step = FILE_BUILD;
    }   /* fall through */
    case FILE_BUILD: {
        struct rx_recipe *recipe = &rx_recipes[file_count];
#ifdef XPP_RECIPES_CARD_FILMS
        /* File numbers resolve before the film scan, even for missing files.
         * Give a display-name reference the completed film catalog. */
        if (v.film_simulation[0] && FM_FilmFiles_pending && FM_FilmFiles_pending() &&
            rx_film_code(v.film_simulation) < 0) return;
#endif
        memset(recipe, 0, sizeof *recipe);
        build_step(recipe, file_resolved);
        strcpy(recipe->file, entry->name);
        recipe->valid = 1;
#ifdef XPP_RECIPES_EDITOR
        if (FM_EditorRecipe_fromSettingsRecipe(&v, &written_look, &rx_editor_lookup))
            (void)FM_RecipeStore_put(recipe->file, recipe->name, &written_look,
                                     protection(recipe));
#endif
        ++file_count;
        files_next(0);
        /* fall through */
    }
    case FILE_READ:
        while (file_count < RX_MAX && file_entry < list_count[folder]) {
            entry = FM_RecipeListing_file(&listing, file_entry);
            if (entry && (folder == FM_RECIPE_CSETTING || !custom_file(entry->name)) &&
                entry->bytes > 0 && entry->bytes < RX_TEXT) {
                files_batch();
                if (!FM_Cardio_read(&file_job, FM_RecipeFolder_path(folder), entry->name, file_io, sizeof file_io))
                    file_step = FILE_READ_WAIT;
                return;
            }
            ++file_entry;
        }
        if (!FM_RecipeListing_next(&listing)) { files_ready(); return; }
#ifdef XPP_CARDIO_BATCH
        FM_Cardio_endBatch(&file_job);
#endif
        listing.entries = entries[listing.folder];
        file_entry = 0;
        file_step = FILE_LIST;
        return;
    default:
        return;
    }
}

static void files_saved(int result)
{
#ifdef XPP_CARDIO_BATCH
    FM_Cardio_endBatch(&file_job);
#endif
    file_step = FILE_READY;
    if (result >= 0) {
        if (save_kind != RX_DELETE) save_values = written;
        commit_save();
        result = rx_save_result;
#ifdef XPP_RECIPES_EDITOR
        /* The store itself adds or removes an editor's recipe when its request ends. One it changes is shown
         * as written: RECIPES' own save of the same recipe may have come in between. */
        if (editor_save && (save_kind == RX_SAVE_NEW || save_kind == RX_DELETE)) {}
        else if (save_kind == RX_DELETE) FM_RecipeStore_remove(save_file);
        else if (written_look.size)
            (void)FM_RecipeStore_put(save_file, written.name, &written_look, protection(&written));
#endif
    }
    saved(result);
}

static void files_save(void)
{
    int result, length;
    files_batch();
    switch (file_step) {
    case FILE_READY:
        if (save_kind == RX_SAVE_NEW || save_kind == RX_SAVE_COPY) {
            result = files_new_name();
            if (result < 0) { files_saved(result); return; }
        } else strcpy(save_file, rx_recipes[save_index].file);
        if (save_kind == RX_DELETE) {
            if (!FM_Cardio_delete(&file_job, FM_CardioEpochMedium(epoch), FM_RecipeFolder_path(file_origin(save_file)),
                                  save_file))
                file_step = FILE_DELETE_WAIT;
            return;
        }
        if (save_kind == RX_SAVE_NEW) {
            file_length = source_length = 0;
            file_step = FILE_FORMAT;
            return;
        }
        strcpy(source_file, rx_recipes[save_index].file);
        if (!FM_Cardio_read(&file_job, FM_RecipeFolder_path(file_origin(source_file)), source_file, file_io, sizeof file_io))
            file_step = FILE_SOURCE_WAIT;
        return;
    case FILE_SOURCE_WAIT:
        if (file_job.state != FM_CARDIO_DONE) { files_saved(-5); return; }
        if (file_job.length <= 0 || file_job.length >= RX_TEXT) { files_saved(-22); return; }
        source_length = recipe_text(file_io, file_job.length);
        if (source_length == -16) return;
        if (source_length < 0) { files_saved(source_length); return; }
        file_length = file_job.length;
        file_step = FILE_FORMAT;
        return;
    case FILE_FORMAT:
        length = format(save_kind, source_length ? text : 0, source_length, source_file);
        if (length == -16) return;
        if (length <= 0 || length >= RX_TEXT) { files_saved(length < 0 ? length : -28); return; }
        memset(&written, 0, sizeof written);
        result = rx_parse(&written, out, length);
        if (result == -16) return;
        if (result < 0) { files_saved(result); return; }
#ifdef XPP_RECIPES_EDITOR
        if (!FM_EditorRecipe_fromSettingsRecipe(&v, &written_look, &rx_editor_lookup)) written_look.size = 0;
#endif
        memcpy(file_io, out, (unsigned int)length);
        /* One write in place: a new file is created; a replaced recipe is
         * overwritten from its start, padded so it never gets shorter. */
        if (replaces_recipe(save_kind) && file_length > length) {
            memset(file_io + length, '\n', (unsigned int)(file_length - length));
            length = file_length;
        }
        if (FM_Cardio_writeAt(&file_job, FM_CardioEpochMedium(epoch),
                                FM_RecipeFolder_path(replaces_recipe(save_kind) ? file_origin(save_file) : FM_RECIPE_CSETTING),
                                save_file, file_io, length, 0)) {
            files_saved(-22);
            return;
        }
        file_step = FILE_WRITE_WAIT;
        return;
    case FILE_WRITE_WAIT:
        if (file_job.state == FM_CARDIO_BUSY) return;
        files_saved(file_job.state == FM_CARDIO_DONE ? 1 : -5);
        return;
    case FILE_DELETE_WAIT:
        files_saved(file_job.state == FM_CARDIO_DONE ? 0 : -5);
        return;
    default:
        return;
    }
}

#ifdef XPP_RECIPES_EDITOR
static int editor_works(void) { return ui_mode == XPP_UI_MODE_PLAY && FM_RecipeStore_wanted(); }
static int editor_step(void);
#endif
static void tick(void)
{
    unsigned int now = FM_Cardio_mediaEpoch();
    int blocked;
    if (now != epoch) {
        epoch = now;
        if (file_job.state == FM_CARDIO_BUSY) FM_Cardio_abandon(&file_job);
        files_forget_settings();
        files_reset();
        rx_count = 0;
        rx_source = RX_SOURCE_NONE;
        rx_state = RX_NO_CARD;
        if (rx_save_pending) saved(FM_CARDIO_WRITES_REFUSED);
        else { ++rx_generation; notify_catalog(); }
    }
    if (files_notice) notify_catalog();
    if (!FM_Cardio_ready()) {
#ifdef XPP_CARDIO_BATCH
        FM_Cardio_endBatch(&file_job);
#endif
        if (rx_state != RX_NO_CARD) { rx_state = RX_NO_CARD; ++rx_generation; notify_catalog(); }
#ifdef XPP_RECIPES_EDITOR
        FM_RecipeStore_setCard(1, 0);           /* says CHECK THE CARD, not READING CARD */
#endif
        return;
    }
    if (rx_state == RX_NO_CARD) rx_state = RX_LOADING;
    loaded_track();
    blocked = ui_mode != 3;
#ifdef XPP_RECIPES_EDITOR
    if (editor_step()) return;
    if (editor_works()) blocked = 0;            /* the RAW editor lists and saves recipes in playback */
#endif
    blocked = blocked || (ui_capture_state != 0 && ui_capture_state != 2) ||
              ui_capture_block || raw_backup_flag;
#ifdef XPP_CARDIO_BATCH
    if (blocked || (rx_save_pending && menu_open)) FM_Cardio_endBatch(&file_job);
#endif
    if (file_job.state == FM_CARDIO_BUSY || FM_Cardio_busy() || blocked) return;
    if (rx_state == RX_LOADING) files_scan();
#ifdef XPP_RECIPES_EDITOR
    /* An editor's request does not wait for stock's menu under it, nor does a save of RECIPES' before it. */
    else if (rx_save_pending && (!menu_open || FM_RecipeStore_request())) files_save();
#else
    else if (rx_save_pending && !menu_open) files_save();
#endif
}
void FM_Recipes_continue(void)
{
    tick();
}
#else
static X70_SHARED struct FM_NativeSettingsTicket bundle_ticket;
static void tick(void)
{
    int status;
    unsigned int now = FM_Cardio_mediaEpoch();
    /* Card state for the menu text: a removed card's catalog is gone at once; the next card's
     * bundle is read by lib/settings once the camera is idle. */
    if (now != epoch) {
        epoch = now;
        if (rx_state == RX_READY && rx_loaded >= 0 && rx_loaded < rx_count) strcpy(rx_reload_file, rx_recipes[rx_loaded].file);
        rx_count = 0;
        rx_state = RX_LOADING;
        ++rx_generation;
        (void)x70_menu_post(rx_catalog_ready);
    }
    if (!FM_Cardio_ready()) {
        if (rx_state != RX_NO_CARD && !rx_save_pending) {
            rx_state = RX_NO_CARD;
            rx_count = 0;
            ++rx_generation;
            (void)x70_menu_post(rx_catalog_ready);
        }
    } else if (rx_state == RX_NO_CARD) rx_state = RX_LOADING;
    status = x70_settings_load_status(&rx_bundle_settings);
    if (status < 0 && rx_state == RX_LOADING) {          /* read failed (lib/settings rereads it) */
        rx_source = RX_SOURCE_READ_FAILED;
        rx_count = 0;
        rx_state = RX_READY;
        ++rx_generation;
        (void)x70_menu_post(rx_catalog_ready);
    }
    loaded_track();
    if (!rx_save_pending) { FM_NativeSettingsReleaseTicket(&bundle_ticket); return; }
    struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&bundle_ticket);
    if (!answer.requested) {
        const char *t;
        int n;
        if (status != 1 || !(t = x70_settings_text(&rx_bundle_settings, &n))) { saved(status < 0 ? status : -5); return; }
        if (save_kind == RX_SAVE_NEW || save_kind == RX_SAVE_COPY) {
            int named = name_step(t, n);
            if (!named) return;                                  /* more of the bundle next tick */
            if (save_kind == RX_SAVE_COPY) strcpy(source_file, rx_recipes[save_index].file);
            if (named < 0 && !free_name(save_file, t, n)) { saved(-28); return; }
        } else {
            strcpy(save_file, rx_recipes[save_index].file);
            strcpy(source_file, save_file);
        }
        FM_NativeSettingsRequestSave(&rx_bundle_settings,&bundle_ticket);
        return;
    }
    if (answer.state==FM_SETTINGS_SAVE_PENDING) return;
    FM_NativeSettingsReleaseTicket(&bundle_ticket);
    if (answer.state==FM_SETTINGS_SAVE_FAILED) {
        saved(answer.failure==FM_SETTINGS_CAPACITY?-28:answer.failure==FM_SETTINGS_CODEC?-22:-5);
        return;
    }
    commit_save();
    saved(rx_save_result);
}
#endif

/* ---- SETTINGS.JSN sections ---- */

/* "recipe_marks", the X70's format: {"favorites":"A.JSN B.JSN","hidden":"...","order":"..."}. */
#define MARKS_MAX RX_MAX
struct mark_set { char file[MARKS_MAX][13]; int count; };
X70_SHARED struct mark_set rx_favorites, rx_hidden, rx_order;
static char marks_buffer[3 * (MARKS_MAX * 13 + 24) + 64];
static struct mark_set fresh[3];
static char names[MARKS_MAX * 13 + 13];
#ifdef XPP_RECIPES_FILES
static unsigned int marks_epoch, pins_epoch;
static int pins_known;
#endif
static int set_find(const struct mark_set *set, const char *file)
{
    int i;
    for (i = 0; i < set->count; ++i) if (!strcmp(set->file[i], file)) return i;
    return -1;
}
static int mark_read(enum FM_RecipeMark mark, const char *name)
{
    struct mark_set *set = &fresh[mark];
    char *file = set->file[set->count];
    if (set->count == MARKS_MAX) return -28;
    strcpy(file, name);
    FM_RecipeFile_upper(file);
    if (set_find(set, file) >= 0) return -22;
    ++set->count;
    return 0;
}
static int marks_decode(const char *document, int length)
{
    int result;
    memset(fresh, 0, sizeof fresh);
    result = FM_RecipeMarks_decode(document, length, (1u << FM_RECIPE_MARKS) - 1u, names, sizeof names, mark_read);
    if (result < 0) return result;
    rx_favorites = fresh[FM_RECIPE_FAVORITES];
    rx_hidden = fresh[FM_RECIPE_HIDDEN];
    rx_order = fresh[FM_RECIPE_ORDER];
#ifdef XPP_RECIPES_FILES
    marks_epoch = FM_Cardio_mediaEpoch();
    if (rx_state == RX_READY && marks_epoch == epoch) {
        rx_marks_changed();
        notify_catalog();
    }
#else
    if (rx_state == RX_READY) notify_catalog();
#endif
    return 1;
}
static void emit_set(struct x70_json_writer *writer, const char *key, const struct mark_set *set, int *first)
{
    int i, used = 0;
    if (!set->count) return;
    for (i = 0; i < set->count && i < MARKS_MAX; ++i) {
        int n = (int)strlen(set->file[i]);
        if (i) names[used++] = ' ';
        memcpy(names + used, set->file[i], (unsigned int)n);
        used += n;
    }
    names[used] = 0;
    if (!*first) x70_json_text(writer, ",");
    *first = 0;
    x70_json_quote(writer, key, 16);
    x70_json_text(writer, ":");
    x70_json_quote(writer, names, (int)sizeof names);
}
static int marks_encode(struct x70_json_writer *writer)
{
    int first = 1;
    x70_json_text(writer, "{");
    emit_set(writer, "favorites", &rx_favorites, &first);
    emit_set(writer, "hidden", &rx_hidden, &first);
    emit_set(writer, "order", &rx_order, &first);
    x70_json_text(writer, "}");
    return writer->error;
}
X70_SHARED struct x70_settings_file rx_marks_settings =
    X70_SETTINGS_SECTION("recipe_marks", marks_decode, marks_encode, marks_buffer, sizeof marks_buffer, 0);

/* "recipes": the X70's C1-C7 pin map ({"c1".."c7": file names, "active"}), shared with an X70 card. PIN TO writes a
 * slot and names the recipe here; UNPIN and DELETE drop the names (the camera-resident slot stays, as on the X70). */
static settings_recipes_t pins;
static char pins_buffer[512];
static int pins_decode(const char *document, int length)
{
    settings_recipes_t candidate;
    int slot;
    if (FM_RecipePlaces_decode(document, length, &candidate) < 0) return -22;
    FM_RecipeFile_upper(candidate.current);
    for (slot = 1; slot <= FM_RECIPE_SLOTS; ++slot) FM_RecipeFile_upper(FM_RecipePlaces_slot(&candidate, slot));
#ifdef XPP_RECIPES_FILES
    pins_epoch = FM_Cardio_mediaEpoch();
    pins_known = 1;
#endif
    pins = candidate;
    return 1;
}
static int pins_encode(struct x70_json_writer *writer) { return json_emit_settings_recipes(&pins, 0, writer); }
X70_SHARED struct x70_settings_file rx_pins_settings =
#ifdef XPP_RECIPES_EDITOR
    /* .play: the map changes no shooting setting, and the RAW editor needs it when the camera was
     * switched on in playback. */
    X70_SETTINGS_SECTION("recipes", pins_decode, pins_encode, pins_buffer, sizeof pins_buffer, 0, .play = 1);
#else
    X70_SETTINGS_SECTION("recipes", pins_decode, pins_encode, pins_buffer, sizeof pins_buffer, 0);
#endif

static int set_put(struct mark_set *set, const char *file, int on);
static int set_put_file(int which, const char *file, int on)
{ return set_put(which == 0 ? &rx_favorites : which == 1 ? &rx_hidden : &rx_order, file, on); }
static char *pin_name(int slot) { return FM_RecipePlaces_slot(&pins, slot + 1); }
static int pins_forget(const char *file)
{
    int slot, changed = 0;
    for (slot = 0; slot < FM_RECIPE_SLOTS; ++slot)
        if (!strcmp(pin_name(slot), file)) { pin_name(slot)[0] = 0; changed = 1; }
    return changed;
}
/* The file pinned to C(slot + 1), "" for none. */
const char *rx_pin_file(int slot) { const char *f = pin_name(slot); return f ? f : ""; }
/* Bit n: the file is pinned to C(n + 1). */
unsigned int rx_pins_of(const char *file)
{
    unsigned int mask = 0;
    int n;
    for (n = 0; n < 7 && file && file[0]; ++n) if (!strcmp(pin_name(n), file)) mask |= 1u << n;
    return mask;
}
#ifdef XPP_RECIPES_FILES
int rx_pins_ready(void)
{
    return pins_known && pins_epoch == epoch &&
        x70_settings_load_status(&rx_pins_settings) == 1;
}

int rx_auto_update(void) { return pins_known && pins.auto_update; }

int rx_set_auto_update(int enabled)
{
    if (!rx_pins_ready()) return 0;
    pins.auto_update = enabled != 0;
    FM_NativeSettingsRequestSave(&rx_pins_settings, 0);
    return 1;
}
#endif
/* Name file for C(slot + 1) ("" clears it); the map is saved when the camera is idle. 1 changed, 0 not, -22 bad. */
int rx_pin_set(int slot, const char *file)
{
    char *f = pin_name(slot);
    if (!f || !file || strlen(file) >= sizeof pins.c1) return -22;
#ifdef XPP_RECIPES_FILES
    char name[sizeof pins.c1];
    if (!rx_pins_ready()) return -5;
    strcpy(name, file);
    if (name[0] && !file_name(name)) return -22;
    file = name;
#endif
    if (!strcmp(f, file)) return 0;
#ifdef XPP_RECIPES_FILES
    if (file[0]) (void)pins_forget(file);
#endif
    strcpy(f, file);
    FM_NativeSettingsRequestSave(&rx_pins_settings, 0);
    return 1;
}
int rx_unpin(const char *file)
{
#ifdef XPP_RECIPES_FILES
    if (!rx_pins_ready()) return 0;
#endif
    int changed = file && file[0] ? pins_forget(file) : 0;
    if (changed) FM_NativeSettingsRequestSave(&rx_pins_settings, 0);
    return changed;
}

/* Flags from the sets (after a catalog read or a marks load). */
void rx_marks_changed(void)
{
    int i;
    for (i = 0; i < rx_count; ++i) {
        rx_recipes[i].favorite = set_find(&rx_favorites, rx_recipes[i].file) >= 0;
        rx_recipes[i].hidden = set_find(&rx_hidden, rx_recipes[i].file) >= 0;
    }
}
#ifdef XPP_RECIPES_EDITOR
/* ---- the editors' store (lib/recipe-store) ----
 * A request goes in two steps: the file through the same save as RECIPES' own, then the slot in the
 * C1..C7 map of SETTINGS.JSN. The camera's own slot is not written: a recall takes the slot's recipe
 * file, and PIN TO in RECIPES still writes the slot itself. */
static struct FM_EditorRecipeItem editor_bank[FM_ED_RECIPES_MAX] X70_DATA_REGION_ZERO(recipes_editor_bank);
enum { EDITOR_SLOT_TICKS = 25 };        /* 5 s for SETTINGS.JSN to be read */

static void editor_saved(int result)
{
    if (result < 0) {
        editor.phase = EDITOR_IDLE;
        FM_RecipeStore_complete(0, "");
        return;
    }
    strcpy(editor.file, save_file);
    editor.phase = EDITOR_SLOT;
    editor.tries = 0;
}

static void editor_begin(const struct FM_RecipeStoreRequest *request)
{
    const int index = request->file[0] ? rx_find(request->file) : -1;
    int result = -22;
    editor.tries = 0;
    if (request->op == FM_RECIPE_ASSIGN) {
        strcpy(editor.file, request->file);
        editor.phase = EDITOR_SLOT;
        return;
    }
    /* RECIPES' own save first: it works in `written` until it ends, and its result waits for the menu. */
    if (rx_save_pending || rx_save_result) return;
    if (index >= 0) {
        written = rx_recipes[index];
        if (request->op == FM_RECIPE_RENAME) strcpy(written.name, request->name);
        if (request->op == FM_RECIPE_LOCK) written.protected_file = request->locked;
        result = request->op == FM_RECIPE_ERASE ? rx_request_delete(index) :
            rx_request_save(index, request->op == FM_RECIPE_RENAME ? RX_SAVE_RENAME :
                            request->op == FM_RECIPE_LOCK ? RX_SAVE_PROTECTION : RX_SAVE_UPDATE, &written);
    }
    else if (!request->file[0]) {
        memset(&written, 0, sizeof written);
        strcpy(written.name, request->name);
        result = rx_request_save(-1, RX_SAVE_NEW, &written);
    }
    if (result == -16) return;
    if (result < 0) { FM_RecipeStore_complete(0, ""); return; }
    editor_save = 1;
    save_look = request->op == FM_RECIPE_SAVE ? &request->look : 0;
    editor.phase = EDITOR_SAVING;
}

/* 1 while a slot waits for SETTINGS.JSN. */
static int editor_step(void)
{
    const int pins_read = pins_known && pins_epoch == epoch && x70_settings_load_status(&rx_pins_settings) == 1;
    const int ready = rx_state == RX_READY && pins_read;
    const struct FM_RecipeStoreRequest *request;
    int slot;
    FM_RecipeStore_setCard(ready, files_writable &&
                           FM_CardioCheckMedium(FM_CardioEpochMedium(epoch)) == FM_CARDIO_MEDIUM_OK);
    FM_RecipeStore_setFlushing(pins_read && rx_pins_settings.io.save_request != 0);
    if (!ready) return 0;
    if (rx_loaded_resume_state == 2) {
        const int loaded = rx_loaded;
        FM_RecipeStore_setLoaded(loaded >= 0 && loaded < rx_count ? rx_recipes[loaded].file : "", rx_changed_mask != 0);
    }
    request = FM_RecipeStore_request();
    if (!request) {
        for (slot = 0; slot < 7; ++slot) FM_RecipeStore_setSlot(slot, rx_pin_file(slot));
        return 0;
    }
    if (editor.phase == EDITOR_IDLE) editor_begin(request);
    if (editor.phase != EDITOR_SLOT) return 0;
    if (request->slot >= 0) {
        const int result = rx_pin_set(request->slot, editor.file);
        if (result == -5 && ++editor.tries < EDITOR_SLOT_TICKS) return 1;
        /* A recipe that was saved stays saved: the slots are then shown as they are. */
        if (result < 0 && request->op == FM_RECIPE_ASSIGN) {
            editor.phase = EDITOR_IDLE;
            FM_RecipeStore_complete(0, "");
            return 0;
        }
    }
    editor.phase = EDITOR_IDLE;
    FM_RecipeStore_complete(1, editor.file);
    ++rx_generation;
    notify_catalog();
    return 0;
}
#endif

static int set_put(struct mark_set *set, const char *file, int on)
{
    int i = set_find(set, file);
    if (on) {
        if (i >= 0) return 0;
        if (set->count >= MARKS_MAX) return -28;
        strcpy(set->file[set->count++], file);
        return 1;
    }
    if (i < 0) return 0;
    memmove(set->file[i], set->file[i + 1], (unsigned int)(set->count - i - 1) * sizeof set->file[0]);
    memset(set->file[--set->count], 0, sizeof set->file[0]);
    return 1;
}
int rx_mark(int index, int which, int on)       /* which 0 favorite, 1 hidden */
{
    int rc;
    if (index < 0 || index >= rx_count) return -22;
    rc = set_put(which ? &rx_hidden : &rx_favorites, rx_recipes[index].file, on);
    if (rc > 0) { rx_marks_changed(); FM_NativeSettingsRequestSave(&rx_marks_settings, 0); }
    return rc;
}
/* Rank of a file in the order set (or RX_MAX + catalog position after the named ones). */
int rx_rank(int index)
{
    int i = set_find(&rx_order, rx_recipes[index].file);
    return i >= 0 ? i : RX_MAX + index;
}
/* Favorites order: the favorites set's. */
int rx_favorite_rank(int index)
{
    int i = set_find(&rx_favorites, rx_recipes[index].file);
    return i >= 0 ? i : RX_MAX + index;
}
/* Write `files` (catalog indices in their new order) as the order (or favorites) set. */
void rx_reorder(const int *files, int count, int favorites)
{
    struct mark_set *set = favorites ? &rx_favorites : &rx_order;
    struct mark_set next_set;
    int i;
    memset(&next_set, 0, sizeof next_set);
    for (i = 0; i < count && next_set.count < MARKS_MAX; ++i)
        strcpy(next_set.file[next_set.count++], rx_recipes[files[i]].file);
    /* Names of the old set not in this group (other files) keep their place after it. */
    for (i = 0; i < set->count && next_set.count < MARKS_MAX; ++i)
        if (set_find(&next_set, set->file[i]) < 0) strcpy(next_set.file[next_set.count++], set->file[i]);
    *set = next_set;
    rx_marks_changed();
    FM_NativeSettingsRequestSave(&rx_marks_settings, 0);
}

/* 0 until the card's value is known, 1 posted to the ui task, 2 the ui task resumed it. */
X70_SHARED volatile int rx_loaded_resume_state;
#ifdef XPP_RECIPES_FILES
static void files_forget_settings(void)
{
    if (marks_epoch != epoch) {
        memset(&rx_favorites, 0, sizeof rx_favorites);
        memset(&rx_hidden, 0, sizeof rx_hidden);
        memset(&rx_order, 0, sizeof rx_order);
    }
    if (pins_epoch != epoch) {
        memset(&pins, 0, sizeof pins);
        pins_known = 0;
    }
    rx_loaded_resume_state = 0;
}

const char *rx_loaded_stored(int *number)
{
    *number = pins.active;
    return pins.current;
}

static void loaded_track(void)
{
    const char *file;
    int number, loaded;
    if (rx_state != RX_READY || !pins_known || pins_epoch != epoch ||
        x70_settings_load_status(&rx_pins_settings) != 1) return;
    if (rx_loaded_resume_state == 0) {
        rx_loaded_resume_state = 1;
        if (x70_menu_post(rx_loaded_resume) < 0) rx_loaded_resume_state = 0;
        return;
    }
    if (rx_loaded_resume_state != 2 || rx_selection_pending()) return;
    loaded = rx_loaded;
    number = rx_active >= 0 && rx_active < 7 ? rx_active + 1 : 0;
    file = loaded >= 0 && loaded < rx_count ? rx_recipes[loaded].file : "";
    if (number == pins.active && !strcmp(file, pins.current)) return;
    strcpy(pins.current, file);
    pins.active = number;
    FM_NativeSettingsRequestSave(&rx_pins_settings, 0);
}
#else
/* "x100f_recipe_loaded": the loaded recipe across power off, {"file": its file name, "active": its C number 1..7}.
 * Stock keeps the applied settings, so the recipe is marked loaded again at the next power on (the X70's
 * resume_active; the X70 keeps only the C number, in "recipes"). Defaults (none loaded) are omitted. */
static char loaded_buffer[64];
static char loaded_file[13];
static int loaded_number;                       /* 1..7, 0 none */
static int loaded_decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    char file[13];
    int at, number = 0, used = 0;
    file[0] = 0;
    if (x70_json_parse(&json, text, length, tokens, 5) < 0 || tokens[0].type != JSMN_OBJECT) return -22;
    if ((at = x70_json_find(&json, 0, "file")) >= 0) {
        if (x70_json_string(&json, at, file, sizeof file) < 0) return -22;
        ++used;
    }
    if ((at = x70_json_find(&json, 0, "active")) >= 0) {
        if (x70_json_integer(&json, at, &number) < 0 || number < 0 || number > 7) return -22;
        ++used;
    }
    if (used != tokens[0].size) return -22;
    strcpy(loaded_file, file);
    loaded_number = number;
    return 1;
}
static int loaded_encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{");
    if (loaded_file[0]) {
        x70_json_text(writer, "\"file\":");
        x70_json_quote(writer, loaded_file, (int)sizeof loaded_file);
    }
    if (loaded_number) {
        if (loaded_file[0]) x70_json_text(writer, ",");
        x70_json_text(writer, "\"active\":");
        x70_json_int(writer, loaded_number);
    }
    x70_json_text(writer, "}");
    return writer->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file rx_loaded_settings =
    X70_SETTINGS_SECTION("x100f_recipe_loaded", loaded_decode, loaded_encode, loaded_buffer, sizeof loaded_buffer, 0);
/* The stored loaded recipe (menu.c's rx_loaded_resume reads it on the ui task). */
const char *rx_loaded_stored(int *number) { *number = loaded_number; return loaded_file; }
/* Timer: once the catalog and the stored value are in, the ui task resumes it; after that every change of the
 * loaded recipe or C number is stored (saved when the camera is idle). A catalog being read is skipped. */
static void loaded_track(void)
{
    const char *file;
    int number, loaded;
    if (rx_loaded_resume_state == 0) {
        if (rx_state == RX_READY && x70_settings_load_status(&rx_loaded_settings) != 0 && x70_menu_post(rx_loaded_resume) >= 0)
            rx_loaded_resume_state = 1;
        return;
    }
    if (rx_loaded_resume_state != 2 || rx_state != RX_READY || !FM_Cardio_ready()) return;
    loaded = rx_loaded;
    number = rx_active >= 0 && rx_active < 7 ? rx_active + 1 : 0;
    file = loaded >= 0 && loaded < rx_count ? rx_recipes[loaded].file : "";
    if (number == loaded_number && !strcmp(file, loaded_file)) return;
    if (strlen(file) >= sizeof loaded_file) return;
    strcpy(loaded_file, file);
    loaded_number = number;
    FM_NativeSettingsRequestSave(&rx_loaded_settings, 0);
}
#endif

/* For the checks: struct rx_recipe's size and the offsets of name, present, value, chrome,
 * skipped, credited, mist_type and tone. */
unsigned int rx_layout[9];
static void start(void)
{
#ifdef XPP_RECIPES_EDITOR
    FM_RecipeStore_bind(editor_bank);
#endif
    rx_layout[0] = sizeof(struct rx_recipe);
    rx_layout[1] = __builtin_offsetof(struct rx_recipe, name);
    rx_layout[2] = __builtin_offsetof(struct rx_recipe, present);
    rx_layout[3] = __builtin_offsetof(struct rx_recipe, value);
    rx_layout[4] = __builtin_offsetof(struct rx_recipe, chrome_effect);
    rx_layout[5] = __builtin_offsetof(struct rx_recipe, skipped);
    rx_layout[6] = __builtin_offsetof(struct rx_recipe, credited);
    rx_layout[7] = __builtin_offsetof(struct rx_recipe, mist_type);
    rx_layout[8] = __builtin_offsetof(struct rx_recipe, tone);
    rx_state = RX_LOADING;
    epoch = FM_Cardio_mediaEpoch();
    (void)x70_settings_start(&rx_marks_settings, 300);
    (void)x70_settings_start(&rx_pins_settings, 300);
#ifdef XPP_RECIPES_FILES
    files_reset();
#else
#ifdef XPP_SETTINGS_BUNDLE_HEAP
    FM_settingsBundlePost = x70_menu_post;
#endif
    (void)x70_settings_start(&rx_bundle_settings, 300);
    (void)x70_settings_start(&rx_loaded_settings, 300);
#endif
    (void)x70_timer_start(&timer, X70_TIMER_PERIODIC, 200, tick);
}
X70_INIT_LATE(start);
#endif

