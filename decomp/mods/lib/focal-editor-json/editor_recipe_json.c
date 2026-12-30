/* Shared lossless converter between packed v2 FM_EditorRecipe and generated
 * lib/settings settings_recipe_t / recipe.schema.json JSON.
 * Placed in data_text_sources: no camera calls, no heap, no VFP/NEON. */
#include "editor_recipe_json.h"

#include <string.h>
#include "fm_json.h"

static const struct FM_EditorRecipeJsonLookup *erj_global_lookup;

void FM_EditorRecipeJson_bindLookup(const struct FM_EditorRecipeJsonLookup *lookup)
{
    erj_global_lookup = lookup;
}

const struct FM_EditorRecipeJsonLookup *FM_EditorRecipeJson_lookup(void)
{
    return erj_global_lookup;
}

/* Stock RAW CONVERSION films by picker key (editor_values.c:83-85).
 * Index 0 matches recipe.schema.json default "Provia". */
static const char *const erj_stock_films[15] = {
    "Provia", "Velvia", "Astia", "Classic Chrome", "PRO Neg. Hi", "PRO Neg. Std",
    "Acros", "Acros+Ye", "Acros+R", "Acros+G",
    "Monochrome", "Monochrome+Ye", "Monochrome+R", "Monochrome+G",
    "Sepia"
};

/* Aspect ratio labels matching editor_values.c:76 and editor_crop.h:8-14. */
static const char *const erj_aspects[6] = {
    "3:2", "4:3", "1:1", "16:9", "5:4", "65:24"
};

/* Non-linear Kelvin table / 50 K (editor_values.c:93-95, 2500K..10000K). */
static const uint8_t erj_kelvin_50[31] = {
    50, 51, 53, 54, 56, 57, 59, 60, 62, 64, 66, 68, 72, 74, 76, 80, 84, 86, 90, 96,
    100, 106, 112, 118, 126, 134, 142, 154, 166, 182, 200
};

/* leak_code order: 0=OFF, 1=LOW, 2=HIGH, 3=MEDIUM (editor_values.c:98). */
static const int erj_leak_levels[4] = {
    SETTINGS_RECIPE_LIGHT_LEAKS_LEVEL_OFF,
    SETTINGS_RECIPE_LIGHT_LEAKS_LEVEL_LOW,
    SETTINGS_RECIPE_LIGHT_LEAKS_LEVEL_HIGH,
    SETTINGS_RECIPE_LIGHT_LEAKS_LEVEL_MEDIUM,
};

static const int erj_wb_modes[12] = {
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_AUTO,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_DAYLIGHT,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_SHADE,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_FLUORESCENT_1,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_FLUORESCENT_2,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_FLUORESCENT_3,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_INCANDESCENT,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_UNDERWATER,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_KELVIN,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_CUSTOM_1,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_CUSTOM_2,
    SETTINGS_RECIPE_WHITE_BALANCE_MODE_CUSTOM_3,
};

static char erj_lost_films[FM_ED_FILM_LOST_COUNT][sizeof(((settings_recipe_t *)0)->film_simulation)];

const char *FM_EditorRecipe_lostFilmName(unsigned int identity)
{
    const unsigned int i = identity - FM_ED_FILM_LOST_FIRST;
    return i < FM_ED_FILM_LOST_COUNT && erj_lost_films[i][0] ? erj_lost_films[i] : 0;
}

static void erj_copy_str(char *dst, const char *src, size_t cap)
{
    if (!cap) return;
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint16_t erj_lost_film(const char *name)
{
    for (unsigned int i = 0; i < FM_ED_FILM_LOST_COUNT; ++i) {
        if (!erj_lost_films[i][0])
            erj_copy_str(erj_lost_films[i], name, sizeof erj_lost_films[i]);
        if (!strncmp(erj_lost_films[i], name, sizeof erj_lost_films[i] - 1u))
            return (uint16_t)(FM_ED_FILM_LOST_FIRST + i);
    }
    return FM_ED_FILM_UNRESOLVED;
}

static int erj_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static void erj_put_u32be(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)(v >> 24);
    b[1] = (uint8_t)(v >> 16);
    b[2] = (uint8_t)(v >> 8);
    b[3] = (uint8_t)v;
}

static uint32_t erj_get_u32be(const uint8_t *b)
{
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
           ((uint32_t)b[2] << 8) | (uint32_t)b[3];
}

static int erj_parse_hex_u32(const char *s, uint32_t *out)
{
    uint32_t v = 0u;
    for (int i = 0; i < 8; ++i) {
        char c = s[i];
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else return 0;
        v = (v << 4) | d;
    }
    if (s[8] != '\0') return 0;
    *out = v;
    return 1;
}

static void erj_format_hex_u32(uint32_t v, char out[9])
{
    static const char hex[] = "0123456789abcdef";
    for (int i = 7; i >= 0; --i) {
        out[i] = hex[v & 0xfu];
        v >>= 4;
    }
    out[8] = '\0';
}

uint32_t FM_EditorRecipe_hashName(const char *name)
{
    uint32_t h = 2166136261u;
    for (; name && *name; ++name) h = (h ^ (uint8_t)*name) * 16777619u;
    return h;
}

const char *FM_EditorRecipe_aspectName(unsigned int index)
{
    return index < 6u ? erj_aspects[index] : erj_aspects[0];
}

unsigned int FM_EditorRecipe_aspectIndex(const char *name)
{
    if (!name || !name[0]) return 0u;
    for (unsigned int i = 0; i < 6u; ++i) {
        if (strcmp(name, erj_aspects[i]) == 0) return i;
    }
    return 0u;
}

/* 0 for an identity that stands for no film. */
static int erj_format_film_id(uint16_t id, char *out, unsigned int cap,
                               const struct FM_EditorRecipeJsonLookup *lookup)
{
    if (cap == 0u) return 0;
    if (id < 15u) {
        erj_copy_str(out, erj_stock_films[id], cap);
        return 1;
    }
    if (id == FM_ED_FILM_UNRESOLVED) return 0;
    if (id >= FM_ED_FILM_LOST_FIRST && id < FM_ED_FILM_LOST_FIRST + FM_ED_FILM_LOST_COUNT) {
        const char *lost = FM_EditorRecipe_lostFilmName(id);
        if (!lost) return 0;
        erj_copy_str(out, lost, cap);
        return 1;
    }
    if (lookup && lookup->film_name) {
        const char *name = lookup->film_name(id);
        if (name && name[0]) {
            erj_copy_str(out, name, cap);
            return 1;
        }
    }
    /* Fallback preserves exact custom/unknown film identity losslessly. */
    char digits[8];
    int n = 0;
    unsigned int v = id;
    do {
        digits[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v && n < 7);
    if ((unsigned int)(5 + n) >= cap) return 0;
    memcpy(out, "film:", 5u);
    for (int i = 0; i < n; ++i) out[5 + i] = digits[n - 1 - i];
    out[5 + n] = '\0';
    return 1;
}

/* Recipe files also carry the names of lib/films/identity for the films with a filter. */
static const struct { const char *name; uint8_t index; } erj_film_aliases[] = {
    {"Standard", 0}, {"Vivid", 1}, {"Soft", 2},
    {"Acros Yellow", 7}, {"Acros Red", 8}, {"Acros Green", 9},
    {"Monochrome STD", 10}, {"Monochrome Yellow", 11}, {"Monochrome Red", 12}, {"Monochrome Green", 13},
};

/* Case, '-', '+' and spaces do not tell two films apart. */
static int erj_same_film(const char *a, const char *b)
{
    for (;;) {
        while (*a == ' ' || *a == '-' || *a == '+') ++a;
        while (*b == ' ' || *b == '-' || *b == '+') ++b;
        if (!*a || !*b) return *a == *b;
        if ((*a++ | 32) != (*b++ | 32)) return 0;
    }
}

/* The editor's index of a stock film, or -1. */
static int erj_stock_film(const char *name)
{
    for (unsigned int i = 0; i < 15u; ++i)
        if (erj_same_film(name, erj_stock_films[i])) return (int)i;
    for (unsigned int i = 0; i < sizeof erj_film_aliases / sizeof erj_film_aliases[0]; ++i)
        if (erj_same_film(name, erj_film_aliases[i].name)) return erj_film_aliases[i].index;
    return -1;
}

static uint16_t erj_parse_film_id(const char *s,
                                  const struct FM_EditorRecipeJsonLookup *lookup)
{
    if (!s || !s[0]) return 0u;
    int stock = erj_stock_film(s);
    if (stock >= 0) return (uint16_t)stock;
    if (lookup && lookup->film_by_name) {
        unsigned int id = lookup->film_by_name(s);
        /* Below 15 it is a stock picker key, whose order differs from the editor's: go by the film's own name. */
        const char *name = id > 0u && id < 15u && lookup->film_name ? lookup->film_name(id) : 0;
        stock = name ? erj_stock_film(name) : -1;
        if (stock >= 0) return (uint16_t)stock;
        if (id >= 15u && id <= 0xffffu) return (uint16_t)id;
    }
    if (strncmp(s, "film:", 5u) == 0) {
        uint32_t v = 0u;
        const char *p = s + 5;
        while (erj_is_digit(*p) && v <= 0xffffu) v = v * 10u + (uint32_t)(*p++ - '0');
        /* A number out of range, or one that would read as a lost film, stays a name. */
        if (p != s + 5 && !*p && v < FM_ED_FILM_UNRESOLVED &&
            v - FM_ED_FILM_LOST_FIRST >= FM_ED_FILM_LOST_COUNT)
            return (uint16_t)v;
    }
    /* Unknown custom film name: NEVER silently turn it into 0 (Provia). */
    return erj_lost_film(s);
}

static uint8_t erj_kelvin_to_index(int32_t kelvin)
{
    int32_t k50 = (kelvin + 25) / 50;
    uint8_t best = 0u;
    int32_t best_diff = 10000;
    for (uint8_t i = 0; i < 31u; ++i) {
        int32_t d = (int32_t)erj_kelvin_50[i] - k50;
        if (d < 0) d = -d;
        if (d < best_diff) {
            best_diff = d;
            best = i;
        }
    }
    return best;
}

static int32_t erj_clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* Pure-integer IEEE-754 helpers (no VFP/NEON and no double ABI under general-regs-only). */
static uint64_t erj_i32_to_double_bits_half(int half_steps)
{
    static const uint64_t bits[13] = {
        0xc000000000000000ULL, /* -2.0 */
        0xbff8000000000000ULL, /* -1.5 */
        0xbff0000000000000ULL, /* -1.0 */
        0xbfe0000000000000ULL, /* -0.5 */
        0x0000000000000000ULL, /*  0.0 */
        0x3fe0000000000000ULL, /*  0.5 */
        0x3ff0000000000000ULL, /*  1.0 */
        0x3ff8000000000000ULL, /*  1.5 */
        0x4000000000000000ULL, /*  2.0 */
        0x4004000000000000ULL, /*  2.5 */
        0x4008000000000000ULL, /*  3.0 */
        0x400c000000000000ULL, /*  3.5 */
        0x4010000000000000ULL, /*  4.0 */
    };
    int idx = half_steps + 4;
    if (idx < 0) idx = 0;
    if (idx > 12) idx = 12;
    return bits[idx];
}

static int erj_double_bits_to_half_steps(uint64_t u)
{
    uint64_t sign = u >> 63;
    int exp = (int)((u >> 52) & 0x7ffU) - 1023;
    uint64_t mant = (u & ((1ULL << 52) - 1ULL)) | (1ULL << 52);
    /* We want round(val * 2.0) clamped to [-4, 8]. */
    int scaled;
    if (exp == 1024) return (u & ((1ULL << 52) - 1ULL)) ? 0 : (sign ? -4 : 8);
    if (exp < -2) return 0;                /* |val| < 0.25 -> 0 */
    if (exp >= 4) return sign ? -4 : 8;    /* |val| >= 16 -> clamp */
    /* Compute |val| * 2 in Q16 fixed-point: shift = 52 - (exp + 1 + 16) = 35 - exp. */
    uint64_t q16 = mant >> (35 - exp);
    scaled = (int)((q16 + 0x8000U) >> 16);
    if (sign) scaled = -scaled;
    if (scaled < -4) scaled = -4;
    if (scaled > 8) scaled = 8;
    return scaled;
}

/* Stock highlight/shadow keys 0..6 are inverted (+4..-2, 4=0).
 * highlight_half/shadow_half: 0=use native, 1..13=-2.0..+4.0 in 0.5 steps. */
static void erj_tone_to_double(uint8_t whole, uint8_t half, double *out)
{
    uint64_t bits = (half >= 1u && half <= 13u)
        ? erj_i32_to_double_bits_half((int)half - 5)
        : erj_i32_to_double_bits_half((4 - (int)whole) * 2);
    memcpy(out, &bits, sizeof bits);
}

static void erj_double_to_tone(const double *val, uint8_t *whole, uint8_t *half)
{
    uint64_t bits = 0;
    memcpy(&bits, val, sizeof bits);
    int steps = erj_double_bits_to_half_steps(bits);
    if (steps & 1) {
        *half = (uint8_t)(steps + 5);
        *whole = (uint8_t)((13u - *half) / 2u);
    } else {
        *half = 0u;
        *whole = (uint8_t)erj_clamp_i32(4 - (steps / 2), 0, 6);
    }
}

/* Writes every field the editor knows into *out and leaves the others alone. */
static int erj_put(const struct FM_EditorRecipe *recipe, settings_recipe_t *out,
                   const struct FM_EditorRecipeJsonLookup *lookup)
{
    if ((recipe->size != FM_ED_RECIPE_BYTES && recipe->size != FM_ED_RECIPE_LUT_BYTES && recipe->size != FM_ED_RECIPE_GRADE_BYTES) ||
        recipe->data[0] != 2u)
        return 0;
    if (!lookup) lookup = erj_global_lookup;

    const uint8_t *b = recipe->data;
    const uint8_t lut_kind = b[1];
    const uint32_t lut_hash = erj_get_u32be(b + 2);
    const uint16_t film_id = (uint16_t)(((uint16_t)b[6] << 8) | b[7]);
    const uint8_t *s = b + 8;       /* settings[0..20] */
    const uint8_t *fx = b + 37;     /* effects[0..9] */
    const uint32_t leak_seed = erj_get_u32be(b + 47);
    const uint8_t *adv = b + 51;    /* curves[20], mix[18] */

    if (!erj_format_film_id(film_id, out->film_simulation,
                            (unsigned int)sizeof out->film_simulation, lookup))
        return 0;

    /* LUT */
    memset(out->lut.path, 0, sizeof out->lut.path);
    if (lut_kind == 1u) {
        out->lut.source = SETTINGS_RECIPE_LUT_SOURCE_SD;
        const char *name = (lookup && lookup->lut_name && lut_hash)
                               ? lookup->lut_name(lut_hash) : 0;
        if (name && name[0]) {
            erj_copy_str(out->lut.path, name, sizeof out->lut.path);
        } else if (lut_hash) {
            memcpy(out->lut.path, "hash:", 5u);
            erj_format_hex_u32(lut_hash, out->lut.path + 5);
        }
    } else if (lut_kind == 2u) {
        out->lut.source = SETTINGS_RECIPE_LUT_SOURCE_BUILTIN;
    } else {
        out->lut.source = SETTINGS_RECIPE_LUT_SOURCE_NONE;
    }
    out->lut.amount = (recipe->size != FM_ED_RECIPE_BYTES)
                          ? (int32_t)recipe->data[FM_ED_RECIPE_BYTES] : 100;

    /* Look settings[0..20] */
    if (s[0] < 16u)
        out->push_pull = (settings_recipe_push_pull_t)(SETTINGS_RECIPE_PUSH_PULL_NEG_2 + s[0]);
    if (s[1] < 3u)
        out->dynamic_range = (settings_recipe_dynamic_range_t)(SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100 + s[1]);

    /* The camera's own GRAIN EFFECT: OFF, WEAK or STRONG, no size. */
    switch (FM_EditorRecipe_grainKey(s[2], s[FM_ED_RECIPE_GRAIN_SOURCE])) {
    case 0u: out->grain.roughness = SETTINGS_RECIPE_GRAIN_ROUGHNESS_STRONG; break;
    case 1u: out->grain.roughness = SETTINGS_RECIPE_GRAIN_ROUGHNESS_WEAK; break;
    default: out->grain.roughness = SETTINGS_RECIPE_GRAIN_ROUGHNESS_OFF; break;
    }
    out->grain.size = SETTINGS_RECIPE_GRAIN_SIZE_SMALL;
    out->grain.native = true;

    if (s[4] < 12u)
        out->white_balance.mode = (settings_recipe_white_balance_mode_t)erj_wb_modes[s[4]];
    out->white_balance.kelvin = (int32_t)erj_kelvin_50[s[5] <= 30u ? s[5] : 0u] * 50;
    out->white_balance.shift_red = erj_clamp_i32((int32_t)s[6] - 9, -9, 9);
    out->white_balance.shift_blue = erj_clamp_i32((int32_t)s[7] - 9, -9, 9);
    /* Stock color/sharpness/nr keys 0..8 are inverted (0=+4, 4=0, 8=-4). */
    out->color = erj_clamp_i32(4 - (int32_t)s[8], -4, 4);
    out->sharpness = erj_clamp_i32(4 - (int32_t)s[9], -4, 4);
    out->noise_reduction = erj_clamp_i32(4 - (int32_t)s[10], -4, 4);
    erj_tone_to_double(s[11], s[13], &out->highlight);
    erj_tone_to_double(s[12], s[14], &out->shadow);
    out->lens_modulation_optimizer = s[15] ? true : false;
    out->color_space = s[16] ? SETTINGS_RECIPE_COLOR_SPACE_ADOBE_RGB
                             : SETTINGS_RECIPE_COLOR_SPACE_SRGB;
    out->clarity = erj_clamp_i32((int32_t)s[17] - 5, -5, 5);
    if (s[18] < 3u)
        out->color_chrome_effect = (settings_recipe_color_chrome_effect_t)(SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF + s[18]);
    if (s[19] < 3u)
        out->color_chrome_fx_blue = (settings_recipe_color_chrome_fx_blue_t)(SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF + s[19]);
    if (s[20] < 3u)
        out->smooth_skin = (settings_recipe_smooth_skin_t)(SETTINGS_RECIPE_SMOOTH_SKIN_OFF + s[20]);

    /* Effects[0..9] + full 32-bit leak_seed */
    if (fx[0] <= 4u)
        out->halation.strength = (settings_recipe_halation_strength_t)(SETTINGS_RECIPE_HALATION_STRENGTH_OFF + fx[0]);
    if (fx[1] <= 2u)
        out->halation.color = (settings_recipe_halation_color_t)(SETTINGS_RECIPE_HALATION_COLOR_WARM + fx[1]);
    if (fx[2] <= 2u)
        out->halation.size = (settings_recipe_halation_size_t)(SETTINGS_RECIPE_HALATION_SIZE_REALISTIC + fx[2]);
    if (fx[3] <= 4u)
        out->mist.grade = (settings_recipe_mist_grade_t)(SETTINGS_RECIPE_MIST_GRADE_OFF + fx[3]);
    if (fx[4] <= 2u)
        out->mist.type = (settings_recipe_mist_type_t)(SETTINGS_RECIPE_MIST_TYPE_BLACK + fx[4]);
    if (fx[5] <= 3u)
        out->light_leaks.level = (settings_recipe_light_leaks_level_t)erj_leak_levels[fx[5]];
    if (fx[6] <= 2u)
        out->light_leaks.color = (settings_recipe_light_leaks_color_t)(SETTINGS_RECIPE_LIGHT_LEAKS_COLOR_WARM + fx[6]);
    out->light_leaks.expired = fx[7] ? true : false;
    out->light_leaks.seed = leak_seed;
    if (fx[8] <= 3u)
        out->vignette = (settings_recipe_vignette_t)(SETTINGS_RECIPE_VIGNETTE_OFF + fx[8]);
    /* Editor highlight_rolloff: 0=OFF, 1=WEAK, 2=STRONG. */
    if (fx[9] == 0u) out->highlight_rolloff = SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_OFF;
    else if (fx[9] == 1u) out->highlight_rolloff = SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_WEAK;
    else if (fx[9] == 2u) out->highlight_rolloff = SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_STRONG;

    /* Tone curves: rgb, red, green, blue (5 points each). */
    {
        struct { int32_t *blacks, *shadows, *midtones, *highlights, *whites; } ch[4] = {
            { &out->tone_curve.rgb.blacks, &out->tone_curve.rgb.shadows,
              &out->tone_curve.rgb.midtones, &out->tone_curve.rgb.highlights,
              &out->tone_curve.rgb.whites },
            { &out->tone_curve.red.blacks, &out->tone_curve.red.shadows,
              &out->tone_curve.red.midtones, &out->tone_curve.red.highlights,
              &out->tone_curve.red.whites },
            { &out->tone_curve.green.blacks, &out->tone_curve.green.shadows,
              &out->tone_curve.green.midtones, &out->tone_curve.green.highlights,
              &out->tone_curve.green.whites },
            { &out->tone_curve.blue.blacks, &out->tone_curve.blue.shadows,
              &out->tone_curve.blue.midtones, &out->tone_curve.blue.highlights,
              &out->tone_curve.blue.whites },
        };
        for (int i = 0; i < 4; ++i) {
            const uint8_t *p = adv + i * 5;
            *ch[i].blacks = (int32_t)p[0] - 128;
            *ch[i].shadows = (int32_t)p[1] - 128;
            *ch[i].midtones = (int32_t)p[2] - 128;
            *ch[i].highlights = (int32_t)p[3] - 128;
            *ch[i].whites = (int32_t)p[4] - 128;
        }
    }

    /* Color mix: red, orange, yellow, green, blue, magenta (h, s, l each). */
    {
        struct { int32_t *hue, *sat, *lum; } band[6] = {
            { &out->color_mix.red.hue, &out->color_mix.red.saturation, &out->color_mix.red.luminance },
            { &out->color_mix.orange.hue, &out->color_mix.orange.saturation, &out->color_mix.orange.luminance },
            { &out->color_mix.yellow.hue, &out->color_mix.yellow.saturation, &out->color_mix.yellow.luminance },
            { &out->color_mix.green.hue, &out->color_mix.green.saturation, &out->color_mix.green.luminance },
            { &out->color_mix.blue.hue, &out->color_mix.blue.saturation, &out->color_mix.blue.luminance },
            { &out->color_mix.magenta.hue, &out->color_mix.magenta.saturation, &out->color_mix.magenta.luminance },
        };
        for (int i = 0; i < 6; ++i) {
            const uint8_t *p = adv + 20 + i * 3;
            *band[i].hue = (int32_t)p[0] - 128;
            *band[i].sat = (int32_t)p[1] - 128;
            *band[i].lum = (int32_t)p[2] - 128;
        }
    }

    /* Color grading: hues, strengths and brightnesses of the three zones, then the balance. */
    memset(&out->color_grading, 0, sizeof out->color_grading);
    if (recipe->size == FM_ED_RECIPE_GRADE_BYTES) {
        const uint8_t *g = b + FM_ED_RECIPE_LUT_BYTES;
        struct { int32_t *hue, *strength, *brightness; } zone[3] = {
            { &out->color_grading.shadows.hue, &out->color_grading.shadows.strength, &out->color_grading.shadows.brightness },
            { &out->color_grading.midtones.hue, &out->color_grading.midtones.strength, &out->color_grading.midtones.brightness },
            { &out->color_grading.highlights.hue, &out->color_grading.highlights.strength, &out->color_grading.highlights.brightness },
        };
        for (int i = 0; i < 3; ++i) {
            *zone[i].hue = ((int32_t)g[i] - 128) * 3;
            *zone[i].strength = (int32_t)g[3 + i] - 128;
            *zone[i].brightness = (int32_t)g[6 + i] - 128;
        }
        out->color_grading.balance = (int32_t)g[9] - 128;
    }
    return 1;
}

int FM_EditorRecipe_toSettingsRecipe(const struct FM_EditorRecipe *recipe,
                                     settings_recipe_t *out,
                                     const struct FM_EditorRecipeJsonLookup *lookup)
{
    if (!recipe || !out) return 0;
    json_defaults_settings_recipe(out);
    return erj_put(recipe, out, lookup);
}

int FM_EditorRecipe_updateSettingsRecipe(const struct FM_EditorRecipe *recipe,
                                         settings_recipe_t *io,
                                         const struct FM_EditorRecipeJsonLookup *lookup)
{
    struct FM_EditorRecipe before;
    if (!recipe || !io) return 0;
    /* What the editor would have shown of the document: a value it shows unchanged is unchanged. */
    if (!FM_EditorRecipe_fromSettingsRecipe(io, &before, lookup)) return 0;
    const uint8_t *was = before.data, *now = recipe->data;
    const settings_recipe_lut_t lut = io->lut;
    const settings_recipe_dynamic_range_t range = io->dynamic_range;
    const settings_recipe_white_balance_t wb = io->white_balance;
    const settings_recipe_highlight_rolloff_t rolloff = io->highlight_rolloff;
    settings_recipe_film_simulation_t film;
    memcpy(film, io->film_simulation, sizeof film);

    if (!erj_put(recipe, io, lookup)) return 0;

    /* The fields the editor holds more coarsely than the document. */
    if (!memcmp(was + 1, now + 1, 5)) {
        const int32_t amount = io->lut.amount;
        const int same = (before.size == FM_ED_RECIPE_BYTES ? 100u : was[FM_ED_RECIPE_BYTES]) ==
            (recipe->size == FM_ED_RECIPE_BYTES ? 100u : now[FM_ED_RECIPE_BYTES]);
        io->lut = lut;
        if (!same) io->lut.amount = amount;
    } else {
        memset(io->lut.name, 0, sizeof io->lut.name);   /* the other LUT's title */
    }
    if (!memcmp(was + 6, now + 6, 2)) memcpy(io->film_simulation, film, sizeof film);
    if (was[8 + 1] == now[8 + 1]) io->dynamic_range = range;
    if (was[8 + 4] == now[8 + 4]) io->white_balance.mode = wb.mode;
    if (was[8 + 5] == now[8 + 5]) io->white_balance.kelvin = wb.kelvin;
    if (was[37 + 9] == now[37 + 9]) io->highlight_rolloff = rolloff;
    return 1;
}

int FM_EditorRecipe_fromSettingsRecipe(const settings_recipe_t *look,
                                       struct FM_EditorRecipe *out,
                                       const struct FM_EditorRecipeJsonLookup *lookup)
{
    if (!look || !out) return 0;
    if (!lookup) lookup = erj_global_lookup;

    memset(out, 0, sizeof *out);
    uint8_t *b = out->data;
    b[0] = 2u;

    /* LUT kind + hash */
    uint8_t lut_kind = 0u;
    uint32_t lut_hash = 0u;
    if (look->lut.source == SETTINGS_RECIPE_LUT_SOURCE_SD) {
        lut_kind = 1u;
        if (strncmp(look->lut.path, "hash:", 5u) == 0) {
            (void)erj_parse_hex_u32(look->lut.path + 5, &lut_hash);
        } else if (look->lut.path[0]) {
            if (lookup && lookup->lut_hash) lut_hash = lookup->lut_hash(look->lut.path);
            if (!lut_hash) lut_hash = FM_EditorRecipe_hashName(look->lut.path);
        }
    } else if (look->lut.source == SETTINGS_RECIPE_LUT_SOURCE_BUILTIN) {
        lut_kind = 2u;
    }
    b[1] = lut_kind;
    erj_put_u32be(b + 2, lut_hash);

    /* Film identity */
    const uint16_t film_id = erj_parse_film_id(look->film_simulation, lookup);
    if (film_id == FM_ED_FILM_UNRESOLVED) return 0;
    b[6] = (uint8_t)(film_id >> 8);
    b[7] = (uint8_t)film_id;

    /* settings[0..20] */
    uint8_t *s = b + 8;
    if (look->push_pull >= SETTINGS_RECIPE_PUSH_PULL_NEG_2 &&
        look->push_pull <= SETTINGS_RECIPE_PUSH_PULL_POS_3)
        s[0] = (uint8_t)(look->push_pull - SETTINGS_RECIPE_PUSH_PULL_NEG_2);
    else s[0] = 6u; /* 0 EV */
    if (look->dynamic_range >= SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100 &&
        look->dynamic_range <= SETTINGS_RECIPE_DYNAMIC_RANGE_DR_400)
        s[1] = (uint8_t)(look->dynamic_range - SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100);

    /* The camera has neither a size nor AUTO: LARGE takes its strength, AUTO is OFF. */
    s[2] = look->grain.roughness == SETTINGS_RECIPE_GRAIN_ROUGHNESS_STRONG ? 0u
         : look->grain.roughness == SETTINGS_RECIPE_GRAIN_ROUGHNESS_WEAK ? 1u : 2u;
    s[FM_ED_RECIPE_GRAIN_SOURCE] = FM_ED_GRAIN_CAMERA;

    for (uint8_t i = 0; i < 12u; ++i) {
        if ((int)look->white_balance.mode == erj_wb_modes[i]) {
            s[4] = i;
            break;
        }
    }
    s[5] = erj_kelvin_to_index(look->white_balance.kelvin);
    s[6] = (uint8_t)(erj_clamp_i32(look->white_balance.shift_red, -9, 9) + 9);
    s[7] = (uint8_t)(erj_clamp_i32(look->white_balance.shift_blue, -9, 9) + 9);
    /* Stock color/sharpness/nr keys 0..8 are inverted (0=+4, 4=0, 8=-4). */
    s[8] = (uint8_t)erj_clamp_i32(4 - look->color, 0, 8);
    s[9] = (uint8_t)erj_clamp_i32(4 - look->sharpness, 0, 8);
    s[10] = (uint8_t)erj_clamp_i32(4 - look->noise_reduction, 0, 8);
    erj_double_to_tone(&look->highlight, &s[11], &s[13]);
    erj_double_to_tone(&look->shadow, &s[12], &s[14]);
    s[15] = look->lens_modulation_optimizer ? 1u : 0u;
    s[16] = (look->color_space == SETTINGS_RECIPE_COLOR_SPACE_ADOBE_RGB) ? 1u : 0u;
    s[17] = (uint8_t)(erj_clamp_i32(look->clarity, -5, 5) + 5);
    if (look->color_chrome_effect >= SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF &&
        look->color_chrome_effect <= SETTINGS_RECIPE_COLOR_CHROME_EFFECT_STRONG)
        s[18] = (uint8_t)(look->color_chrome_effect - SETTINGS_RECIPE_COLOR_CHROME_EFFECT_OFF);
    if (look->color_chrome_fx_blue >= SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF &&
        look->color_chrome_fx_blue <= SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_STRONG)
        s[19] = (uint8_t)(look->color_chrome_fx_blue - SETTINGS_RECIPE_COLOR_CHROME_FX_BLUE_OFF);
    if (look->smooth_skin >= SETTINGS_RECIPE_SMOOTH_SKIN_OFF &&
        look->smooth_skin <= SETTINGS_RECIPE_SMOOTH_SKIN_STRONG)
        s[20] = (uint8_t)(look->smooth_skin - SETTINGS_RECIPE_SMOOTH_SKIN_OFF);

    /* Default neutral crop[0..7] */
    uint8_t *c = b + 29;
    c[0] = 0u; c[1] = 100u; /* zoom 100 */
    c[2] = 0u;              /* aspect 3:2 */
    c[3] = 0u;              /* turn 0 */
    c[4] = 0u;              /* mirror 0 */
    c[5] = 30u;             /* angle 0 */
    c[6] = 100u;            /* pan_x 0 */
    c[7] = 100u;            /* pan_y 0 */

    /* effects[0..9] + full 32-bit leak_seed */
    uint8_t *fx = b + 37;
    if (look->halation.strength >= SETTINGS_RECIPE_HALATION_STRENGTH_OFF &&
        look->halation.strength <= SETTINGS_RECIPE_HALATION_STRENGTH_ULTRA)
        fx[0] = (uint8_t)(look->halation.strength - SETTINGS_RECIPE_HALATION_STRENGTH_OFF);
    if (look->halation.color >= SETTINGS_RECIPE_HALATION_COLOR_WARM &&
        look->halation.color <= SETTINGS_RECIPE_HALATION_COLOR_RED)
        fx[1] = (uint8_t)(look->halation.color - SETTINGS_RECIPE_HALATION_COLOR_WARM);
    if (look->halation.size >= SETTINGS_RECIPE_HALATION_SIZE_REALISTIC &&
        look->halation.size <= SETTINGS_RECIPE_HALATION_SIZE_LARGE)
        fx[2] = (uint8_t)(look->halation.size - SETTINGS_RECIPE_HALATION_SIZE_REALISTIC);
    if (look->mist.grade >= SETTINGS_RECIPE_MIST_GRADE_OFF &&
        look->mist.grade <= SETTINGS_RECIPE_MIST_GRADE_1)
        fx[3] = (uint8_t)(look->mist.grade - SETTINGS_RECIPE_MIST_GRADE_OFF);
    if (look->mist.type >= SETTINGS_RECIPE_MIST_TYPE_BLACK &&
        look->mist.type <= SETTINGS_RECIPE_MIST_TYPE_WARM)
        fx[4] = (uint8_t)(look->mist.type - SETTINGS_RECIPE_MIST_TYPE_BLACK);
    for (uint8_t i = 0; i < 4u; ++i) {
        if ((int)look->light_leaks.level == erj_leak_levels[i]) {
            fx[5] = i;
            break;
        }
    }
    if (look->light_leaks.color >= SETTINGS_RECIPE_LIGHT_LEAKS_COLOR_WARM &&
        look->light_leaks.color <= SETTINGS_RECIPE_LIGHT_LEAKS_COLOR_RAINBOW)
        fx[6] = (uint8_t)(look->light_leaks.color - SETTINGS_RECIPE_LIGHT_LEAKS_COLOR_WARM);
    fx[7] = look->light_leaks.expired ? 1u : 0u;
    if (look->vignette >= SETTINGS_RECIPE_VIGNETTE_OFF &&
        look->vignette <= SETTINGS_RECIPE_VIGNETTE_STRONG)
        fx[8] = (uint8_t)(look->vignette - SETTINGS_RECIPE_VIGNETTE_OFF);
    if (look->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_OFF) fx[9] = 0u;
    else if (look->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_WEAK ||
             look->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_MEDIUM) fx[9] = 1u;
    else if (look->highlight_rolloff == SETTINGS_RECIPE_HIGHLIGHT_ROLLOFF_STRONG) fx[9] = 2u;
    erj_put_u32be(b + 47, look->light_leaks.seed);

    /* curves[20], mix[18] */
    uint8_t *adv = b + 51;
    {
        const struct { int32_t blacks, shadows, midtones, highlights, whites; } ch[4] = {
            { look->tone_curve.rgb.blacks, look->tone_curve.rgb.shadows,
              look->tone_curve.rgb.midtones, look->tone_curve.rgb.highlights,
              look->tone_curve.rgb.whites },
            { look->tone_curve.red.blacks, look->tone_curve.red.shadows,
              look->tone_curve.red.midtones, look->tone_curve.red.highlights,
              look->tone_curve.red.whites },
            { look->tone_curve.green.blacks, look->tone_curve.green.shadows,
              look->tone_curve.green.midtones, look->tone_curve.green.highlights,
              look->tone_curve.green.whites },
            { look->tone_curve.blue.blacks, look->tone_curve.blue.shadows,
              look->tone_curve.blue.midtones, look->tone_curve.blue.highlights,
              look->tone_curve.blue.whites },
        };
        for (int i = 0; i < 4; ++i) {
            uint8_t *p = adv + i * 5;
            p[0] = (uint8_t)(erj_clamp_i32(ch[i].blacks, -30, 30) + 128);
            p[1] = (uint8_t)(erj_clamp_i32(ch[i].shadows, -30, 30) + 128);
            p[2] = (uint8_t)(erj_clamp_i32(ch[i].midtones, -30, 30) + 128);
            p[3] = (uint8_t)(erj_clamp_i32(ch[i].highlights, -30, 30) + 128);
            p[4] = (uint8_t)(erj_clamp_i32(ch[i].whites, -30, 30) + 128);
        }
    }
    {
        const struct { int32_t hue, sat, lum; } band[6] = {
            { look->color_mix.red.hue, look->color_mix.red.saturation, look->color_mix.red.luminance },
            { look->color_mix.orange.hue, look->color_mix.orange.saturation, look->color_mix.orange.luminance },
            { look->color_mix.yellow.hue, look->color_mix.yellow.saturation, look->color_mix.yellow.luminance },
            { look->color_mix.green.hue, look->color_mix.green.saturation, look->color_mix.green.luminance },
            { look->color_mix.blue.hue, look->color_mix.blue.saturation, look->color_mix.blue.luminance },
            { look->color_mix.magenta.hue, look->color_mix.magenta.saturation, look->color_mix.magenta.luminance },
        };
        for (int i = 0; i < 6; ++i) {
            uint8_t *p = adv + 20 + i * 3;
            p[0] = (uint8_t)(erj_clamp_i32(band[i].hue, -15, 15) + 128);
            p[1] = (uint8_t)(erj_clamp_i32(band[i].sat, -15, 15) + 128);
            p[2] = (uint8_t)(erj_clamp_i32(band[i].lum, -15, 15) + 128);
        }
    }

    out->size = FM_ED_RECIPE_BYTES;
    if (lut_kind != 0u && look->lut.amount >= 10 && look->lut.amount <= 90) {
        int32_t rounded = ((look->lut.amount + 5) / 10) * 10;
        if (rounded >= 10 && rounded <= 90)
            out->data[out->size++] = (uint8_t)rounded;
    }

    const struct { int32_t hue, strength, brightness; } zone[3] = {
        { look->color_grading.shadows.hue, look->color_grading.shadows.strength, look->color_grading.shadows.brightness },
        { look->color_grading.midtones.hue, look->color_grading.midtones.strength, look->color_grading.midtones.brightness },
        { look->color_grading.highlights.hue, look->color_grading.highlights.strength, look->color_grading.highlights.brightness },
    };
    if (zone[0].strength || zone[1].strength || zone[2].strength ||
        zone[0].brightness || zone[1].brightness || zone[2].brightness) {
        if (out->size == FM_ED_RECIPE_BYTES) out->data[out->size++] = 100u;
        uint8_t *g = out->data + FM_ED_RECIPE_LUT_BYTES;
        for (int i = 0; i < 3; ++i) {
            g[i] = (uint8_t)((erj_clamp_i32(zone[i].hue, 0, 357) + 1) / 3 + 128);
            g[3 + i] = (uint8_t)(erj_clamp_i32(zone[i].strength, 0, 10) + 128);
            g[6 + i] = (uint8_t)(erj_clamp_i32(zone[i].brightness, -10, 10) + 128);
        }
        g[9] = (uint8_t)(erj_clamp_i32(look->color_grading.balance, -10, 10) + 128);
        out->size = FM_ED_RECIPE_GRADE_BYTES;
    }
    return 1;
}

int FM_EditorRecipe_formatJson(const struct FM_EditorRecipe *recipe,
                               const char *name,
                               char *out, unsigned int capacity,
                               const struct FM_EditorRecipeJsonLookup *lookup,
                               settings_recipe_t *scratch)
{
    if (!recipe || !out || capacity == 0u || !scratch) return -1;
    if (!FM_EditorRecipe_toSettingsRecipe(recipe, scratch, lookup)) return -1;
    if (name && name[0]) {
        erj_copy_str(scratch->name, name, sizeof scratch->name);
    }
    struct x70_json_writer w = X70_JSON_WRITER(out, (int)capacity);
    if (json_emit_settings_recipe(scratch, 0, &w) < 0 || w.error) return -1;
    return x70_json_finish(&w);
}

int FM_EditorRecipe_parseJson(const char *text, unsigned int length,
                              struct FM_EditorRecipe *out,
                              char *name_out, unsigned int name_cap,
                              const struct FM_EditorRecipeJsonLookup *lookup,
                              settings_recipe_t *scratch)
{
    if (!text || !length || !out || !scratch) return 0;
    json_defaults_settings_recipe(scratch);
    if (json_parse_settings_recipe_with_len(text, (size_t)length, scratch)) return 0;
    if (!FM_EditorRecipe_fromSettingsRecipe(scratch, out, lookup)) return 0;
    if (name_out && name_cap > 0u) {
        erj_copy_str(name_out, scratch->name, name_cap);
    }
    return 1;
}
