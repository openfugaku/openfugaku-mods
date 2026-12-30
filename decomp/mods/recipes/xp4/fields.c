/* Film name to key and setting application for the X-T3 5.11 recipes (recipes_xp4.h).
 *
 * Mechanism (static analysis of the 5.11 image): setp_apply_row(property, key) looks the row up
 * in the property's conversion table setp_conv_tables[property] by ROW INDEX (0x1d4a8d8 calls
 * 0xf227dc(property, key, 0, column), and 0xff8288 with column selector 0 matches the loop
 * index against key), then the property handler stores that row's c0. A row is
 * {c0, c1, c2, c3 value}, the table ends with a row of 0xffff words. c0 is not the row index
 * (color: row 5 has c0 8), so every field finds the row whose c3 is the wanted value and applies
 * that row's index (key_of). setp_effective_get returns a row index too (0xf227dc selector 1
 * matches c0 and answers the index). A film is its Fujifilm film code, the c3 of its row in the
 * FILM SIMULATION table, and applies the row holding that code like every other field: the codes
 * are the same on every body that has the film, the row order is not (see film_names).
 *
 * c3 values: color, highlight, shadow and sharpness in tenths of a step; white balance shift
 * the shift itself (R property 0x324, B 0x33e); dynamic range 0xffff AUTO, 100, 200, 400;
 * white balance the Fujifilm remote codes; Kelvin the temperature; noise reduction the remote
 * codes; grain effect (0x31, _INPUT_eModeGrain) and color chrome effect (0x32,
 * _INPUT_eModeShadowing) 1 OFF, 2 WEAK, 3 STRONG (verified in setp_conv_tables and
 * setp_apply_row; not yet exercised on the camera).
 *
 * The apply order follows the fields of a recipe: film, dynamic range, white balance, Kelvin,
 * the shift (a shift belongs to a white balance mode, so it follows the mode and Kelvin), then
 * the rest. The pattern follows the X100F recipes xpp fields.c; the X-T3 key and value tables
 * are this file's own.
 *
 * The added films of the film-sims mod are choice keys 0x20.. of lib/films' FILM SIMULATION
 * choice in the body's FILM_BODY_NAMES order (property_ids.json added_films; the generated
 * ids header lists their codes). They are applied through the hooked setp_apply_row, as the stock
 * film menu applies them, and only while that choice is enrolled (film_choice_status 0);
 * without the film-sims mod they stay unsupported.
 *
 * COLOR CHROME FX BLUE and CLARITY have no stock setting on the X-T3: they go to the color-chrome and
 * clarity mods' entries (ColorChrome_recipeApplyBlue, FM_ClaritySet) and are skipped when those
 * mods are not on the SD card.
 *
 * Not supported on this body, left unchanged and not counted: the added films without the
 * film-sims mod and the white balance modes AUTO white priority and AUTO ambience priority (the white
 * balance table has no such row).
 *
 * This describes the X-T3. A body with stock settings the X-T3 lacks names them under its "defines" in
 * lib/stock-settings/xp4/recipe-ids/property_ids.json (RX_*): on the X-T4 2.12, COLOR CHROME FX BLUE, CLARITY, the grain size, the two AUTO
 * priority modes, and a Kelvin property that takes the temperature itself; on the X-S10 3.11, the two AUTO priority
 * modes and the grain size; on the X-E4 2.01, the grain size. On a body with RECIPES_XP4_NATIVE_SETTINGS (property_ids.json defines) every field of a recipe is a stock
 * setting, D RANGE PRIORITY included, and the chooser's OFF puts back the settings of before the first recipe. */
#include "recipes_xp4.h"
#include "fm_recipe_codes.h"
/* The setting ids (FILM_PROPERTY, P_WB, ...) of this target, and what differs from the X-T3 in it (RX_*):
 * lib/stock-settings/xp4/recipe-ids generates the header from its property_ids.json. */
#if !__has_include("recipes_xp4_ids.generated.h")
#error "recipes has no setting ids for this XP4 body: list it in recipe-ids/property_ids.json, or in recipes' unported"
#endif
#include "recipes_xp4_ids.generated.h"
#ifndef RECIPES_XP4_FILM_ACROS_PROPERTY
#define RECIPES_XP4_FILM_ACROS_PROPERTY ACROS_PROPERTY
#endif
#ifndef RECIPES_XP4_FILM_MONO_PROPERTY
#define RECIPES_XP4_FILM_MONO_PROPERTY MONO_PROPERTY
#endif

#ifdef RECIPES_XP4_NATIVE_SETTINGS
/* True when the table has a row at index key that is not the empty marker. */
static int row_exists(const unsigned int *table, int key)
{
    const unsigned int *row = FM_RecipeCode_row(table, key);
    return row && row[0] != FM_RECIPE_ROW_EMPTY;
}

/* The first row whose third word is `size`: GRAIN SIZE has no code, its third word is 0 SMALL, 1 LARGE. */
static int grain_size_key(const unsigned int *table, unsigned int size)
{
    const unsigned int *row;
    int i;
    for (i = 0; (row = FM_RecipeCode_row(table, i)); ++i)
        if (row[2] == size) return i;
    return -1;
}
#endif

#if (defined(P_KELVIN) && !defined(RX_KELVIN_RAW)) || defined(RECIPES_XP4_HOST)   /* only Kelvin takes the nearest row */
/* Row index of the row whose c3 is closest to value (the first on a tie), or -1. */
static int nearest_key(const unsigned int *table, int value)
{
    int i, best = -1, best_distance = 0x7fffffff;
    for (i = 0; FM_RecipeCode_row(table, i); ++i) {
        int v, d;
        if (!FM_RecipeCode_atRow(table, i, &v)) continue;
        d = v > value ? v - value : value - v;
        if (d < best_distance) {
            best_distance = d;
            best = i;
        }
    }
    return best;
}
#endif

static int clamp_int(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

/* ---- Film names and keys ---------------------------------------------------- */

/* The first added-film choice key of the film-sims mod (FILM_BODY_FIRST of every body's film choice). */
#define ADDED_FILM_FIRST 0x20

/* A recipe's film is its Fujifilm film code (lib/recipe-codes): the c3 value of the film's row in the FILM SIMULATION
 * conversion table (setp_conv_tables[FILM_PROPERTY], also the ACROS and MONOCHROME properties' table). The X-T3
 * 5.11 and X-S10 3.11 tables give each film they share the same code; their row order differs
 * (the X-S10 has CLASSIC Neg. and ETERNA BLEACH BYPASS as stock rows 15 and 17, so its ACROS rows
 * are 19-22, the X-T3's 17-20). */

/* The property that applies a film: ACROS and MONOCHROME filters have their own. */
static int film_property(int film)
{
    if (film >= FM_RECIPE_FILM_ACROS && film <= FM_RECIPE_FILM_ACROS_LAST) return RECIPES_XP4_FILM_ACROS_PROPERTY;
    if (film >= FM_RECIPE_FILM_MONOCHROME && film <= FM_RECIPE_FILM_MONOCHROME_LAST) return RECIPES_XP4_FILM_MONO_PROPERTY;
    return FILM_PROPERTY;
}

/* The film-sims added-film key for a film, or -1. Films that some body has in stock (CLASSIC Neg., ETERNA BLEACH
 * BYPASS) are in the list only where this body adds them. */
static int added_film_key(int film)
{
#ifdef RECIPES_XP4_ADDED_FILMS
    static const unsigned char added[] = {RECIPES_XP4_ADDED_FILMS};
    unsigned int n;
    for (n = 0; n < sizeof added; ++n)
        if (added[n] == film) return ADDED_FILM_FIRST + (int)n;
#else
    (void)film;
#endif
    return -1;
}

/* The name of a stock film in the EXIF comment, where it is not the one recipe files use. */
static const char *exif_name(int film)
{
    switch (film) {
    case FM_RECIPE_FILM_MONOCHROME: return "Monochrome";
    case FM_RECIPE_FILM_MONOCHROME + 1: return "Monochrome+Ye";
    case FM_RECIPE_FILM_MONOCHROME + 2: return "Monochrome+R";
    case FM_RECIPE_FILM_MONOCHROME + 3: return "Monochrome+G";
    case FM_RECIPE_FILM_ACROS + 1: return "Acros+Ye";
    case FM_RECIPE_FILM_ACROS + 2: return "Acros+R";
    case FM_RECIPE_FILM_ACROS + 3: return "Acros+G";
    case FM_RECIPE_FILM_CLASSIC_NEGATIVE: return "Classic Neg.";
    case FM_RECIPE_FILM_ETERNA_BLEACH: return "Eterna Bleach Bypass";
    default: return FM_RecipeCode_filmName(film);
    }
}

/* ---- Setting application ---------------------------------------------------- */

#define MODE_REC 3u             /* ui_mode: REC 3, PLAY 4, SETUP_REC 5, SETUP_PLAY 6 */
#define MODE_SETUP_PLAY 6u

#ifndef RECIPES_XP4_HOST
#include "fm_hook.h"
#include "fm_xpp_film_choices.h"
#ifdef RECIPES_XP4_NATIVE_SETTINGS
#include "xpp_menu_stock.h"
#endif

extern volatile unsigned char ui_mode;
extern const unsigned int *const setp_conv_tables[];
void setp_apply_row_hook_stock(void);
void setp_apply_row(unsigned int property, unsigned int key);
/* lib/films' shared FILM SIMULATION choice (xpp/choice.c): 0 once it is enrolled. Absent
 * without the film-sims mod. */
extern volatile int film_choice_status __attribute__((weak));
void setp_effective_get_hook_stock(void);
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);
typedef unsigned int setp_effective_get_fn(unsigned int);

static const unsigned int *conv(unsigned int property) { return setp_conv_tables[property]; }

static void apply_key(unsigned int property, int key)
{
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(property, (unsigned int)key);
}

static void apply_hooked_key(unsigned int property, int key)
{
    setp_apply_row(property, (unsigned int)key);
}

static unsigned int effective_get(unsigned int property)
{
    return FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, setp_effective_get_fn)(property);
}

static int film_choice_enrolled(void) { return &film_choice_status && film_choice_status == 0; }

/* The added film in use over PROVIA (its choice key, or an SD card film's id), or -1 for a stock film. */
static int film_added(void) { return FM_filmCurrentIdentity ? FM_filmCurrentIdentity() : -1; }
#else
#define HOST_TABLES_MAX 16
#define HOST_CALLS_MAX 32

static unsigned char ui_mode = MODE_REC;
static int host_film_choice_status = -1;
static int host_film_added = -1;
static unsigned int host_wb_effective_key;
static struct { unsigned int prop; const unsigned int *table; } host_tables[HOST_TABLES_MAX];
static int host_table_count;
static struct { unsigned int prop; int key; int hooked; } host_calls[HOST_CALLS_MAX];
static int host_call_count;
static struct { unsigned int prop; unsigned int key; } host_effective[HOST_TABLES_MAX];
static int host_effective_count;

static const unsigned int *conv(unsigned int property)
{
    int i;
    for (i = 0; i < host_table_count; ++i)
        if (host_tables[i].prop == property) return host_tables[i].table;
    return 0;
}

static void (*host_during_apply)(void);

static void record_call(unsigned int property, int key, int hooked)
{
    if (host_during_apply) host_during_apply();
    if (host_call_count < HOST_CALLS_MAX) {
        host_calls[host_call_count].prop = property;
        host_calls[host_call_count].key = key;
        host_calls[host_call_count].hooked = hooked;
        ++host_call_count;
    }
}

static void apply_key(unsigned int property, int key) { record_call(property, key, 0); }
static void apply_hooked_key(unsigned int property, int key) { record_call(property, key, 1); }
static unsigned int effective_get(unsigned int property)
{
    int i;
    for (i = 0; i < host_effective_count; ++i)
        if (host_effective[i].prop == property) return host_effective[i].key;
    return property == P_WB ? host_wb_effective_key : 0;
}
static int film_choice_enrolled(void) { return host_film_choice_status == 0; }
static int film_added(void) { return host_film_added; }
#endif

/* 1 when a row with c3 == value was found and applied. */
static int apply_value(unsigned int property, int value)
{
    int key = FM_RecipeCode_rowOf(conv(property), value);
    if (key < 0) return 0;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    if (property == P_NR) apply_hooked_key(property, key);      /* clears a level below stock's */
    else
#endif
        apply_key(property, key);
    return 1;
}

static int current_is_kelvin(void)
{
    int key = FM_RecipeCode_rowOf(conv(P_WB), FM_RECIPE_CODE_KELVIN);
    return key >= 0 && effective_get(P_WB) == (unsigned int)key;
}

#ifdef P_KELVIN
/* The key that sets a Kelvin value: the nearest row, or the temperature itself in the steps the setting takes. */
static int kelvin_key(int kelvin)
{
#if defined(RX_KELVIN_RAW) && defined(RECIPES_XP4_NATIVE_SETTINGS)
    return clamp_int(kelvin, 2500, 10000);
#elif defined(RX_KELVIN_RAW)
    return clamp_int((kelvin + 5) / 10 * 10, 2500, 10000);
#else
    return nearest_key(conv(P_KELVIN), kelvin);
#endif
}
#endif

#ifdef P_KELVIN
static int apply_kelvin(int kelvin)
{
    int key = kelvin_key(kelvin);
    if (key < 0) return 0;
    apply_key(P_KELVIN, key);
    return 1;
}
#endif

#ifdef RECIPES_XP4_NATIVE_SETTINGS
/* Save menu keys rather than translating live settings to the smaller recipe schema. Limit
 * restoration to fields the recipes touched in this session. */
static const struct { uint16_t property; uint32_t field; } settings[] = {
    {FILM_PROPERTY, RecipesXp4_FILM}, {P_DR, RecipesXp4_DR},
    {P_COLOR, RecipesXp4_COLOR}, {P_HIGHLIGHT, RecipesXp4_HIGHLIGHT},
    {P_SHADOW, RecipesXp4_SHADOW}, {P_SHARPNESS, RecipesXp4_SHARPNESS},
    {P_NR, RecipesXp4_NR}, {P_GRAIN, RecipesXp4_GRAIN}, {P_GRAIN_SIZE, RecipesXp4_GRAIN},
    {P_CHROME, RecipesXp4_CHROME}, {P_CHROME_BLUE, RecipesXp4_CHROME_BLUE},
    {P_CLARITY, RecipesXp4_CLARITY}, {P_DR_PRIORITY, RecipesXp4_DR_PRIORITY}
};
enum { SETTING_COUNT = sizeof settings / sizeof settings[0] };
static struct recipe_snapshot {
    unsigned int touched;
    unsigned int keys[SETTING_COUNT];
    unsigned int wb, kelvin;
    /* Each WB mode owns its own shift. Zero means not modified, else key + 1. */
    uint8_t shifts[FM_RECIPE_ROWS][2];
} before;

static void remember_settings(void)
{
    if (before.touched) return;
    for (unsigned int i = 0; i < SETTING_COUNT; ++i) {
        unsigned int prop = settings[i].property;
#ifndef RECIPES_XP4_HOST
        if ((prop == FILM_PROPERTY || prop == P_NR) && xpp_menu_stock_extra(prop, &before.keys[i]))
            continue;
#endif
        unsigned int key = effective_get(prop);
        before.keys[i] = row_exists(conv(prop), key) ? key : FM_RECIPE_ROW_EMPTY;
    }
    before.wb = effective_get(P_WB);
#ifdef P_KELVIN
    before.kelvin = effective_get(P_KELVIN);
#endif
}

static void remember_shift(void)
{
    unsigned int wb = effective_get(P_WB);
    if (wb >= FM_RECIPE_ROWS || before.shifts[wb][0]) return;
    unsigned int r = effective_get(P_SHIFT_R), b = effective_get(P_SHIFT_B);
    if (!row_exists(conv(P_WB), wb) || !row_exists(conv(P_SHIFT_R), r) ||
        !row_exists(conv(P_SHIFT_B), b)) return;
    before.shifts[wb][0] = r + 1;
    before.shifts[wb][1] = b + 1;
}

void RecipesXp4_forget(void)
{
    before = (struct recipe_snapshot){0};
}

void RecipesXp4_restore(void)
{
    if (!before.touched || ui_mode < MODE_REC || ui_mode > MODE_SETUP_PLAY) return;
    if (before.touched & RecipesXp4_DR_PRIORITY) {
        int off = FM_RecipeCode_rowOf(conv(P_DR_PRIORITY), 0x8000);
        if (off >= 0) apply_key(P_DR_PRIORITY, off);
    }
    /* Restore each modified mode's tuning, then select the original mode. */
    if ((before.touched & (RecipesXp4_WB | RecipesXp4_SHIFT | RecipesXp4_KELVIN)) &&
        row_exists(conv(P_WB), before.wb)) {
        for (unsigned int wb = 0; wb < FM_RECIPE_ROWS; ++wb) {
            if (!before.shifts[wb][0]) continue;
            apply_key(P_WB, wb);
            apply_key(P_SHIFT_R, before.shifts[wb][0] - 1);
            apply_key(P_SHIFT_B, before.shifts[wb][1] - 1);
        }
#ifdef P_KELVIN
        if ((before.touched & RecipesXp4_KELVIN) && before.kelvin >= 2500 && before.kelvin <= 10000) {
            int kelvin = FM_RecipeCode_rowOf(conv(P_WB), FM_RECIPE_CODE_KELVIN);
            if (kelvin >= 0) {
                apply_key(P_WB, kelvin);
                (void)apply_kelvin((int)before.kelvin);
            }
        }
#endif
        apply_key(P_WB, before.wb);
    }
    /* As in apply, DR priority must come after DR and tones. */
    for (unsigned int i = 0; i < SETTING_COUNT; ++i) {
        unsigned int prop = settings[i].property, key = before.keys[i];
        if (!(before.touched & settings[i].field) || key == FM_RECIPE_ROW_EMPTY) continue;
        if (prop == FILM_PROPERTY || prop == P_NR) apply_hooked_key(prop, key);
        else apply_key(prop, key);
    }
    RecipesXp4_forgetLoaded();
    RecipesXp4_forget();
}
#endif

/* ---- The recipe in use ------------------------------------------------------ */

/* Written on the UI task only. RecipesXp4_nameOfSettings reads it on any task and core (recipe-exif's Exif writer) and
 * never waits: loaded_set is the number of the apply that name and settings are of, and 0 from before the first
 * setting changes until both are complete. A reader takes the number before it reads them and compares it after. */
static char loaded_name[RECIPES_XP4_NAME_MAX + 1];
static RecipesXp4_Recipe loaded_settings;      /* what RecipesXp4_readCurrent answered right after the apply */
static unsigned int loaded_set, applies;

void RecipesXp4_forgetLoaded(void)
{
    __atomic_store_n(&loaded_set, 0, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);    /* seen as 0 before anything an apply writes next */
}

/* The recipe's settings are in. The file name loses its extension. */
static void remember_loaded(const RecipesXp4_Recipe *r)
{
    const char *name = r->name[0] ? r->name : r->file;
    unsigned int i;
    for (i = 0; i < sizeof loaded_name - 1 && name[i] && !(name == r->file && name[i] == '.'); ++i)
        loaded_name[i] = name[i];
    loaded_name[i] = '\0';
    (void)RecipesXp4_readCurrent(&loaded_settings);
    if (i > 0) __atomic_store_n(&loaded_set, ++applies, __ATOMIC_RELEASE);
}

const char *RecipesXp4_loadedName(void)
{
    return loaded_set ? loaded_name : 0;
}

int RecipesXp4_nameOfSettings(const RecipesXp4_Recipe *settings, char name[RECIPES_XP4_NAME_MAX + 1], int *edited)
{
    const unsigned char *a = (const unsigned char *)settings, *b = (const unsigned char *)&loaded_settings;
    const unsigned int set = __atomic_load_n(&loaded_set, __ATOMIC_ACQUIRE);
    unsigned int i;
    int differs = 0;
    *edited = 0;
    if (!set) return 0;
    for (i = 0; i < sizeof *settings && !differs; ++i)      /* readCurrent clears both, padding too */
        differs = a[i] != b[i];
    for (i = 0; i < sizeof loaded_name - 1; ++i) name[i] = loaded_name[i];
    name[i] = '\0';
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&loaded_set, __ATOMIC_RELAXED) != set) return 0;
    *edited = differs;
    return 1;
}

int RecipesXp4_apply(const RecipesXp4_Recipe *r)
{
    unsigned int p = r->present;
    int applied = 0, wb_ok = 1, kelvin_mode;

    if (ui_mode < MODE_REC || ui_mode > MODE_SETUP_PLAY) return -1;
    RecipesXp4_forgetLoaded();
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    remember_settings();
#endif

    if (p & RecipesXp4_FILM) {
        int film = r->film_key, property = film_property(film), key = -1;
        /* The row holding the film's code; a code the body's table lacks is never applied as a row. */
        if (film > 0 && film <= FM_RECIPE_FILM_REALA_ACE) key = FM_RecipeCode_rowOf(conv((unsigned int)property), film);
        if (key >= 0) {
            if (property == FILM_PROPERTY && film_choice_enrolled())
                apply_hooked_key((unsigned int)property, key);  /* clears an added film */
            else
                apply_key((unsigned int)property, key);
            ++applied;
        } else if (added_film_key(film) >= 0 && film_choice_enrolled()) {
            apply_hooked_key(FILM_PROPERTY, added_film_key(film));
            ++applied;
        }
    }
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    if (!applied) p &= ~RecipesXp4_FILM;
    /* D RANGE PRIORITY is off while DR and the tones are set; a recipe's own comes last. */
    if (p & RecipesXp4_DR_PRIORITY)
        applied += apply_value(P_DR_PRIORITY, 0x8000);
#endif
    if (p & RecipesXp4_DR)
        applied += apply_value(P_DR, r->dr == 0 ? 0xffff : r->dr);

    kelvin_mode = current_is_kelvin();
    if (p & RecipesXp4_WB) {
        int code = FM_RecipeCode_whiteBalance(r->wb);
        wb_ok = code >= 0 && apply_value(P_WB, code);
        if (wb_ok) {
            ++applied;
            kelvin_mode = code == FM_RECIPE_CODE_KELVIN;
        } else {
            kelvin_mode = 0;
            p &= ~(RecipesXp4_WB | RecipesXp4_SHIFT);
        }
    }
    if (!kelvin_mode) p &= ~RecipesXp4_KELVIN;
#ifdef P_KELVIN     /* a body whose Kelvin is unproven has no P_KELVIN: property_ids.json "skip" */
    if (wb_ok && (p & RecipesXp4_KELVIN))
        applied += apply_kelvin(r->kelvin);
#else
    (void)kelvin_mode;
#endif
    if (wb_ok && (p & RecipesXp4_SHIFT)) {
#ifdef RECIPES_XP4_NATIVE_SETTINGS
        remember_shift();
#endif
        applied += apply_value(P_SHIFT_R, clamp_int(r->shift_r, -9, 9));
        applied += apply_value(P_SHIFT_B, clamp_int(r->shift_b, -9, 9));
    }
    if (p & RecipesXp4_COLOR)
        applied += apply_value(P_COLOR, clamp_int(r->color, -4, 4) * 10);
    if (p & RecipesXp4_HIGHLIGHT)
        applied += apply_value(P_HIGHLIGHT, clamp_int(r->highlight, -2 * RECIPES_XP4_TONE_SCALE,
                                   4 * RECIPES_XP4_TONE_SCALE) * (10 / RECIPES_XP4_TONE_SCALE));
    if (p & RecipesXp4_SHADOW)
        applied += apply_value(P_SHADOW, clamp_int(r->shadow, -2 * RECIPES_XP4_TONE_SCALE,
                                   4 * RECIPES_XP4_TONE_SCALE) * (10 / RECIPES_XP4_TONE_SCALE));
    if (p & RecipesXp4_SHARPNESS)
        applied += apply_value(P_SHARPNESS, clamp_int(r->sharpness, -4, 4) * 10);
    if (p & RecipesXp4_NR)
        applied += apply_value(P_NR, FM_RecipeCode_noiseReduction(r->nr));
    if (p & RecipesXp4_GRAIN) {
        int grain = clamp_int(r->grain, 0, 2);
        applied += apply_value(P_GRAIN, grain + 1);
#ifdef RECIPES_XP4_NATIVE_SETTINGS
        int size_key = grain_size_key(conv(P_GRAIN_SIZE), !!r->grain_large);
        if (size_key >= 0 && !r->grain_size_unknown) {
            apply_key(P_GRAIN_SIZE, size_key);
            ++applied;
        }
#elif defined(RX_STOCK_GRAIN_SIZE)
        if (grain > 0 && !r->grain_size_unknown)
            apply_key(P_GRAIN_SIZE, (int)(r->grain_large ? RX_GRAIN_SIZE_LARGE_KEY : RX_GRAIN_SIZE_SMALL_KEY));
#endif
    }
    if (p & RecipesXp4_CHROME)
        applied += apply_value(P_CHROME, clamp_int(r->chrome, 0, 2) + 1);
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    if (p & RecipesXp4_CHROME_BLUE)
        applied += apply_value(P_CHROME_BLUE, clamp_int(r->chrome_blue, 0, 2) + 1);
    if (p & RecipesXp4_CLARITY)
        applied += apply_value(P_CLARITY, clamp_int(r->clarity, -5, 5) * 10);
    if ((p & RecipesXp4_DR_PRIORITY) && r->dr_priority > 0 && r->dr_priority <= 3)
        applied += apply_value(P_DR_PRIORITY, 4 - r->dr_priority);
    if (applied) before.touched |= p;
#else
    if ((p & RecipesXp4_CHROME_BLUE) && ColorChrome_recipeApplyBlue) {
        ColorChrome_recipeApplyBlue(clamp_int(r->chrome_blue, 0, 2), 1);
        ++applied;
    }
#ifdef RX_STOCK_BLUE
    else if (p & RecipesXp4_CHROME_BLUE)
        applied += apply_value(P_BLUE, clamp_int(r->chrome_blue, 0, 2) + 1);
#endif
    if ((p & RecipesXp4_CLARITY) && FM_ClaritySet) {
        FM_ClaritySet(clamp_int(r->clarity, -5, 5), 1);
        ++applied;
    }
#ifdef RX_STOCK_CLARITY
    else if (p & RecipesXp4_CLARITY)
        applied += apply_value(P_CLARITY, clamp_int(r->clarity, -5, 5) * 10);
#endif
#endif
    remember_loaded(r);
    return applied;
}

#ifdef RECIPES_XP4_HOST
/* Host test accessors (never linked into firmware). */
int RecipesXp4_fieldsNearestKey(const unsigned int *table, int value) { return nearest_key(table, value); }
int RecipesXp4_fieldsClamp(int value, int low, int high) { return clamp_int(value, low, high); }
int RecipesXp4_fieldsFilmProperty(int key) { return film_property(key); }

void RecipesXp4_hostReset(void)
{
    ui_mode = MODE_REC;
    host_film_choice_status = -1;
    host_film_added = -1;
    host_during_apply = 0;
    host_wb_effective_key = 0;
    host_table_count = 0;
    host_call_count = 0;
    host_effective_count = 0;
    loaded_set = 0;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    RecipesXp4_forget();
#endif
}
void RecipesXp4_hostSetTable(unsigned int prop, const unsigned int *table)
{
    if (host_table_count < HOST_TABLES_MAX) {
        host_tables[host_table_count].prop = prop;
        host_tables[host_table_count].table = table;
        ++host_table_count;
    }
}
void RecipesXp4_hostSetWbKey(unsigned int key) { host_wb_effective_key = key; }
void RecipesXp4_hostSetEffectiveKey(unsigned int prop, unsigned int key)
{
    int i;
    for (i = 0; i < host_effective_count; ++i)
        if (host_effective[i].prop == prop) {
            host_effective[i].key = key;
            return;
        }
    if (host_effective_count < HOST_TABLES_MAX) {
        host_effective[host_effective_count].prop = prop;
        host_effective[host_effective_count].key = key;
        ++host_effective_count;
    }
}
void RecipesXp4_hostSetFilmChoiceStatus(int status) { host_film_choice_status = status; }
void RecipesXp4_hostDuringApply(void (*call)(void)) { host_during_apply = call; }
void RecipesXp4_hostSetFilmAdded(int film) { host_film_added = film; }
void RecipesXp4_hostSetUiMode(unsigned char mode) { ui_mode = mode; }
int RecipesXp4_hostCallCount(void) { return host_call_count; }
unsigned int RecipesXp4_hostCallProp(int i) { return host_calls[i].prop; }
int RecipesXp4_hostCallKey(int i) { return host_calls[i].key; }
int RecipesXp4_hostCallHooked(int i) { return host_calls[i].hooked; }
int RecipesXp4_hostRecipeSize(void) { return (int)sizeof(RecipesXp4_Recipe); }
#endif

/* ---- The current stock values, in recipe units ------------------------------- */

/* The c3 value of the row the property currently shows (setp_effective_get answers a row index),
 * or 0 when the row is missing or holds no value. */
static int current_c3(unsigned int property, int *value)
{
    return FM_RecipeCode_atRow(conv(property), (int)effective_get(property), value);
}

/* A tenths value as whole steps within [low, high]; 0 when it is a fraction or out of range. */
static int current_steps(unsigned int property, int low, int high, signed char *out)
{
    int v;
    if (!current_c3(property, &v) || v % 10 || v / 10 < low || v / 10 > high) return 0;
    *out = (signed char)(v / 10);
    return 1;
}

/* A tenths value within [low, high] whole steps, keeping half steps (e.g. +1.5 -> 15). */
static int current_tenths(unsigned int property, int low, int high, signed char *out)
{
    int v;
    if (!current_c3(property, &v) || v < low * 10 || v > high * 10) return 0;
    *out = (signed char)v;
    return 1;
}

#ifdef P_KELVIN
static int current_kelvin(int *value)
{
#ifdef RX_KELVIN_RAW
    *value = (int)effective_get(P_KELVIN);
    return *value >= 2500 && *value <= 10000;
#else
    return current_c3(P_KELVIN, value) && *value > 0 && *value <= 0xffff;
#endif
}
#endif

unsigned int RecipesXp4_readCurrent(RecipesXp4_Recipe *out)
{
    unsigned int present = 0, i;
    int v, wb = -1;
    unsigned char *clear = (unsigned char *)out;
    for (i = 0; i < sizeof *out; ++i) clear[i] = 0;
    out->film_key = RECIPES_XP4_FILM_NONE;

    if ((v = film_added()) > 0)
        out->film_key = (short)v;       /* stock's film is PROVIA, which is not what the picture gets */
    else if (current_c3(FILM_PROPERTY, &v) && exif_name(v)) {
        const char *name = exif_name(v);
        unsigned int n;
        for (n = 0; n < sizeof out->film_name - 1 && name[n]; ++n) out->film_name[n] = name[n];
        out->film_key = (short)v;
        present |= RecipesXp4_FILM;
    }
    if (current_c3(P_DR, &v) && (v == 0xffff || v == 100 || v == 200 || v == 400)) {
        out->dr = (short)(v == 0xffff ? 0 : v);
        present |= RecipesXp4_DR;
    }
    if (current_c3(P_WB, &v) && (wb = FM_RecipeCode_whiteBalanceMode(v, -1)) >= 0) {
        out->wb = (unsigned char)wb;
        present |= RecipesXp4_WB;
    }
#ifdef P_KELVIN
    if (wb == RecipesXp4_WB_KELVIN && current_kelvin(&v)) {
        out->kelvin = (unsigned short)v;
        present |= RecipesXp4_KELVIN;
    }
#endif
    {
        int r, b;
        if (wb >= 0 && current_c3(P_SHIFT_R, &r) && current_c3(P_SHIFT_B, &b) &&
            r >= -9 && r <= 9 && b >= -9 && b <= 9) {
            out->shift_r = (signed char)r;
            out->shift_b = (signed char)b;
            present |= RecipesXp4_SHIFT;
        }
    }
    if (current_steps(P_COLOR, -4, 4, &out->color)) present |= RecipesXp4_COLOR;
    if (current_steps(P_HIGHLIGHT, -2, 4, &out->highlight)) present |= RecipesXp4_HIGHLIGHT;
    if (current_steps(P_SHADOW, -2, 4, &out->shadow)) present |= RecipesXp4_SHADOW;
    if (current_tenths(P_HIGHLIGHT, -2, 4, &out->highlight_tenths)) present |= RecipesXp4_HIGHLIGHT_TENTHS;
    if (current_tenths(P_SHADOW, -2, 4, &out->shadow_tenths)) present |= RecipesXp4_SHADOW_TENTHS;
    if (current_steps(P_SHARPNESS, -4, 4, &out->sharpness)) present |= RecipesXp4_SHARPNESS;
    if (current_c3(P_NR, &v) && FM_RecipeCode_noiseReductionSteps(v, 9) != 9) {
        out->nr = (signed char)FM_RecipeCode_noiseReductionSteps(v, 0);
        present |= RecipesXp4_NR;
    }
    if (current_c3(P_GRAIN, &v) && v >= 1 && v <= 3) {
        out->grain = (unsigned char)(v - 1);
#ifdef RX_STOCK_GRAIN_SIZE
        int key = (int)effective_get(P_GRAIN_SIZE);
        if (key == (int)RX_GRAIN_SIZE_LARGE_KEY) {
            out->grain_large = 1;
            out->grain_size_unknown = 0;
        } else if (key == (int)RX_GRAIN_SIZE_SMALL_KEY) {
            out->grain_large = 0;
            out->grain_size_unknown = 0;
        } else {
            out->grain_size_unknown = 1;
        }
#else
        out->grain_size_unknown = 1;
#endif
        present |= RecipesXp4_GRAIN;
    }
    if (current_c3(P_CHROME, &v) && v >= 1 && v <= 3) {
        out->chrome = (unsigned char)(v - 1);
        present |= RecipesXp4_CHROME;
    }
    if (&color_chrome_blue && color_chrome_blue >= 0 && color_chrome_blue <= 2) {
        out->chrome_blue = (unsigned char)color_chrome_blue;
        present |= RecipesXp4_CHROME_BLUE;
    }
#ifdef RX_STOCK_BLUE
    else if (current_c3(P_BLUE, &v) && v >= 1 && v <= 3) {
        out->chrome_blue = (unsigned char)(v - 1);
        present |= RecipesXp4_CHROME_BLUE;
    }
#endif
    if (FM_ClarityValue) {
        out->clarity = (signed char)clamp_int(FM_ClarityValue(), -5, 5);
        present |= RecipesXp4_CLARITY;
    }
#ifdef RX_STOCK_CLARITY
    else if (current_steps(P_CLARITY, -5, 5, &out->clarity))
        present |= RecipesXp4_CLARITY;
#endif
#ifdef RX_UNREAD
    {
        static const unsigned short unread[] = {RX_UNREAD};
        _Static_assert(sizeof unread < sizeof out->unread, "the last word is the Kelvin's");
        for (i = 0; i < sizeof unread / sizeof unread[0]; ++i)
            out->unread[i] = (unsigned short)effective_get(unread[i]);
        if (wb == RecipesXp4_WB_KELVIN)
            out->unread[i] = (unsigned short)effective_get(RX_UNREAD_KELVIN);
    }
#endif
    out->present = present;
    return present;
}

#ifndef RECIPES_XP4_HOST
/* WB SHIFT per custom setting (lib/custom-setting-extras). Stock X-T3 C1-C7 keep the white balance
 * mode but not its R/B shift: a shift belongs to the mode and every slot shares it. The slot keeps
 * the live shift as (R + 10) * 100 + (B + 10); recall applies it after stock has put the slot's
 * mode and Kelvin back. 0, a slot saved before this, leaves the shift as it is. */
#include "fm_custom_extra.h"

static int shift_now(unsigned int property, int *value)
{
    int v;
    if (!current_c3(property, &v) || v < -9 || v > 9) return 0;
    *value = v;
    return 1;
}

static int wb_shift_extra_get(void)
{
    int r, b;
    if (!shift_now(P_SHIFT_R, &r) || !shift_now(P_SHIFT_B, &b)) return 0;
    return (r + 10) * 100 + (b + 10);
}

static void wb_shift_extra_set(int value)
{
    int r = value / 100 - 10, b = value % 100 - 10;
    if (value <= 0 || r < -9 || r > 9 || b < -9 || b > 9) return;
    (void)apply_value(P_SHIFT_R, r);
    (void)apply_value(P_SHIFT_B, b);
}

static const struct FM_CustomExtra wb_shift_extra = {"wb_shift", 0, wb_shift_extra_get, wb_shift_extra_set};
FM_CUSTOM_EXTRA_ENROLL(wb_shift_extra);
#endif
