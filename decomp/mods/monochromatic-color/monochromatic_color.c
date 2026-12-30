/* MONOCHROMATIC COLOR, as on the X-E4: a SHOOTING MENU row after FILM
 * SIMULATION opening WARM-COOL and MAGENTA-GREEN, each -9..+9, for
 * MONOCHROME, its Ye/R/G filters and the four ACROS films.
 *
 * The tint is the stock still engine's own: SEPIA's hue stage (FFF44500 bit
 * 12, FFF44544..5c), which scan_compute_nibble_coefficients fills with code
 * constants (0, 0, 512, 136, -120; bytes 16, 16) and only SEPIA enables.
 * A toned monochrome still gets the same stage with its (Cr, Cb) vector
 * set from the two values, written into the region block by the serializer
 * hook hue-stage-probe uses (NOTES.md). No per-shot CPU pass.
 *
 * Each still records both values in its MakerNote; RAW CONVERSION opens
 * with the RAF's values in its own WARM-COOL and MAGENTA-GREEN rows and
 * develops with those. */
#include "fm_film_contribution.h"
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "x70_makernote.h"
#include "native_state_target.h"
#include "fm_raw_conversion.h"
#include "tint.generated.h"
#include "film_sims.h"
#include "connectivity/ptp/vendor/imaging_config/scan_paired_coefficients.h"
#include "api/connectivity.h"

extern struct x70_menu_node ui_raw_conversion_node;

#define LIMIT 9

/* Scan options: processing film index (2 is MONOCHROME and its filters) and
 * the selection (mod films: the native value; ACROS is 20..23). */
#define OPTION_FILM 0x108
#define OPTION_SELECTED 0x114
#define FILM_MONOCHROME 2
#define FILM_SEPIA 3
#define ACROS_FIRST 20u
#define ACROS_COUNT 4u

/* Region block (FFF44500..578) bytes: the stage enable, bank 0's five
 * halfwords (axis Cr, Cb; width; vector Cr, Cb), bank 1 and two gains. */
#define REGION_ENABLE 3
#define REGION_BANKS 0x46
#define REGION_BANK_WORDS 10
#define REGION_GAINS 0x5a
#define SEPIA_WIDTH 512
#define UNITY_GAIN 16
/* {Cr, Cb} vector units per step, index step + LIMIT (tint.json). */
static const short warm_cool_tint[2 * LIMIT + 1][2] = MONOCHROMATIC_TINT_WARM_COOL;
static const short magenta_green_tint[2 * LIMIT + 1][2] = MONOCHROMATIC_TINT_MAGENTA_GREEN;

X70_SHARED volatile int monochromatic_warm_cool, monochromatic_magenta_green;
/* RAW CONVERSION's values, set from the converted RAF when it opens (0
 * without a tag). Stills are captured only in the shooting mode (3);
 * outside it only RAW conversions develop them, with these. */
X70_SHARED volatile int monochromatic_raw_warm_cool, monochromatic_raw_magenta_green;
#define SHOOTING_MODE 3
/* The values a still develops with; both are range-checked where they are set. */
static void effective(int *warm_cool, int *magenta_green)
{
    if (FM_FEATURE_HIDDEN()) {
        *warm_cool = 0;
        *magenta_green = 0;
    } else if (FUJIMOD_NATIVE_MODE() != SHOOTING_MODE) {
        *warm_cool = monochromatic_raw_warm_cool;
        *magenta_green = monochromatic_raw_magenta_green;
    } else {
        *warm_cool = monochromatic_warm_cool;
        *magenta_green = monochromatic_magenta_green;
    }
}

static int valid(int value) { return value >= -LIMIT && value <= LIMIT; }

/* Warm is +Cr -Cb (R > B), green -Cr -Cb (G > R, B); the axes add. */
static int vector(int warm_cool, int magenta_green, int channel)
{
    return warm_cool_tint[warm_cool + LIMIT][channel] + magenta_green_tint[magenta_green + LIMIT][channel];
}

/* ---- Settings: {"warm_cool": -9..9, "magenta_green": -9..9}, 0 omitted. ---- */

static char settings_buffer[48];

static int read_value(const struct x70_json *json, const char *key, int *out)
{
    int t = x70_json_find(json, 0, key);
    if (t < 0)
        return 0;
    return x70_json_integer(json, t, out) || !valid(*out) ? -22 : 1;
}

static int monochromatic_decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    int warm_cool = 0, magenta_green = 0, a, b;
    if (x70_json_parse(&json, text, length, tokens, 5) || tokens[0].type != JSMN_OBJECT)
        return -22;
    a = read_value(&json, "warm_cool", &warm_cool);
    b = read_value(&json, "magenta_green", &magenta_green);
    if (a < 0 || b < 0 || a + b != tokens[0].size)
        return -22;
    monochromatic_warm_cool = warm_cool;
    monochromatic_magenta_green = magenta_green;
    return 1;
}

static int monochromatic_encode(struct x70_json_writer *w)
{
    int warm_cool = monochromatic_warm_cool, magenta_green = monochromatic_magenta_green;
    if (!valid(warm_cool) || !valid(magenta_green))
        return -1;
    x70_json_text(w, "{");
    if (warm_cool) {
        x70_json_text(w, "\"warm_cool\":");
        x70_json_int(w, warm_cool);
    }
    if (magenta_green) {
        x70_json_text(w, warm_cool ? ",\"magenta_green\":" : "\"magenta_green\":");
        x70_json_int(w, magenta_green);
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
FM_NATIVE_SETTINGS_SECTION(monochromatic_color_settings, WHEN_READY, "monochromatic-color",
                           monochromatic_decode, monochromatic_encode,
                           settings_buffer, sizeof settings_buffer, 0);

/* ---- Menu. ---- */

static const struct x70_setting_choice steps[] = {
    {"-9", -9}, {"-8", -8}, {"-7", -7}, {"-6", -6}, {"-5", -5}, {"-4", -4}, {"-3", -3}, {"-2", -2},
    {"-1", -1}, {"0", 0}, {"+1", 1}, {"+2", 2}, {"+3", 3}, {"+4", 4}, {"+5", 5}, {"+6", 6},
    {"+7", 7}, {"+8", 8}, {"+9", 9}, {0, 0}
};
/* The declared rows' choices; the setting table above keeps the names the
 * value texts read. */
static const struct FM_ActionChoiceDeclaration action_steps[] = {
    {"-9", -9}, {"-8", -8}, {"-7", -7}, {"-6", -6}, {"-5", -5}, {"-4", -4}, {"-3", -3}, {"-2", -2},
    {"-1", -1}, {"0", 0}, {"+1", 1}, {"+2", 2}, {"+3", 3}, {"+4", 4}, {"+5", 5}, {"+6", 6},
    {"+7", 7}, {"+8", 8}, {"+9", 9}
};

/* Native film values: MONOCHROME, +R, +Ye, +G and ACROS, +Ye, +R, +G. The
 * selected film is read where lib/films locates it for this body: the X70
 * struct's fsim (+0x8c) is +0x88 on the X100T and X30. */
static int monochrome_selected(void)
{
    unsigned int film = *(const volatile unsigned int *)FILM_NATIVE_VALUE_ADDRESS;
    return (film >= 7 && film <= 10) || film - ACROS_FIRST < ACROS_COUNT;
}

extern const struct x70_menu_item monochromatic_warm_cool_item, monochromatic_magenta_green_item;
static void changed_warm_cool(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&monochromatic_warm_cool_item);
}
static void changed_magenta_green(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&monochromatic_magenta_green_item);
}

/* The native row shows both values, WC first. */
void MonochromaticColor_pageText(struct FM_Text *out)
{
    int warm_cool = monochromatic_warm_cool, magenta_green = monochromatic_magenta_green;
    out->resource = 0;
    if (!valid(warm_cool) || !valid(magenta_green)) {
        out->utf8[0] = 0;
        return;
    }
    __builtin_strcpy(out->utf8, "WC");
    __builtin_strcat(out->utf8, steps[warm_cool + LIMIT].name);
    __builtin_strcat(out->utf8, " MG");
    __builtin_strcat(out->utf8, steps[magenta_green + LIMIT].name);
}

enum FM_MenuStatus MonochromaticColor_status(void)
{
    return monochrome_selected() ? FM_MenuStatus_ENABLED : FM_MenuStatus_DISABLED;
}

/* The shooting arrangement omits this row for color films. The stock
 * projection still shows it dimmed, with the same monochrome predicate. */
enum FM_MenuStatus MonochromaticColor_arrangementStatus(void)
{
    return monochrome_selected() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

FM_ACTION(monochromatic_warm_cool, .label = "WARM-COOL", .value = &monochromatic_warm_cool,
          FM_CHOICES(action_steps), .changed = changed_warm_cool,
          .settings = &monochromatic_color_settings);
FM_ACTION(monochromatic_magenta_green, .label = "MAGENTA-GREEN", .value = &monochromatic_magenta_green,
          FM_CHOICES(action_steps), .changed = changed_magenta_green,
          .settings = &monochromatic_color_settings);

FM_MENU(monochromatic_color, PAGE("MONOCHROMATIC COLOR", TEXT(MonochromaticColor_pageText),
                                  STATUS(MonochromaticColor_status)));
FM_MENU_ATTACH(monochromatic_color, AFTER(shooting_film_simulation));
FM_MENU(monochromatic_warm_cool, VALUE(monochromatic_warm_cool));
FM_MENU_ATTACH(monochromatic_warm_cool, IN(monochromatic_color), ORDER(10));
FM_MENU(monochromatic_magenta_green, VALUE(monochromatic_magenta_green));
FM_MENU_ATTACH(monochromatic_magenta_green, IN(monochromatic_color), ORDER(11));

/* ---- The still. ---- */

static unsigned int word(const void *options, unsigned int offset)
{
    return *(const unsigned int *)((const unsigned char *)options + offset);
}

/* Whether a still development with these scan options is toned: a monochrome film with WC or MG nonzero.
 * lib/film-engine records it with the still for color-chrome (FM_FilmStill.toned). */
static int tones(const void *options)
{
    unsigned int film = word(options, OPTION_FILM);
    int warm_cool, magenta_green;
    if (film != FILM_MONOCHROME && (film != 0 || word(options, OPTION_SELECTED) - ACROS_FIRST >= ACROS_COUNT))
        return 0;
    effective(&warm_cool, &magenta_green);
    return warm_cool || magenta_green;
}

/* Runs from thunk.S in the region serializer, before its luma-filter call,
 * on every still development: scan options in r0, the region block in r1.
 * Color films return after one or two loads; the stage stays off at 0, 0,
 * as stock leaves it for monochrome. */
void monochromatic_color_apply(const void *options, unsigned char *region)
{
    short *banks = (short *)(region + REGION_BANKS);
    unsigned int i;
    int warm_cool, magenta_green;
    if (!tones(options))
        return;
    effective(&warm_cool, &magenta_green);
    banks[0] = banks[1] = 0;
    banks[2] = SEPIA_WIDTH;
    banks[3] = (short)vector(warm_cool, magenta_green, 0);
    banks[4] = (short)vector(warm_cool, magenta_green, 1);
    for (i = 5; i != REGION_BANK_WORDS; ++i)
        banks[i] = 0;
    region[REGION_GAINS] = region[REGION_GAINS + 1] = UNITY_GAIN;
    region[REGION_ENABLE] = 1;
}

/* The still luma bands. The stage's chroma, the toning
 * vector included, is scaled by these bands, and scan_compute_paired_coefficients
 * zeroes them for MONOCHROME but builds SEPIA's from its table, so a toned
 * monochrome still takes SEPIA's bands as it takes SEPIA's stage. ACROS
 * develops as film 0 and keeps its own. */
static void edit_bands(const FM_FilmStageEdit *edit)
{
    void *options = edit->development;
    volatile unsigned int *film = (volatile unsigned int *)((char *)options + OPTION_FILM);
    if (*film != FILM_MONOCHROME || !tones(options))
        return;
    *film = FILM_SEPIA;
    scan_compute_paired_coefficients(options, (struct scan_paired_coefficients *)edit->bands);
    *film = FILM_MONOCHROME;
}
FM_FILM_CONTRIBUTION(toning_bands, FM_FILM_STAGE_BANDS, FM_FILM_ORDER_TONING, edit_bands);

static void edit_levels(const FM_FilmStageEdit *edit)
{
    edit->levels->toned = tones(edit->development) != 0;
}
FM_FILM_CONTRIBUTION(toning_levels, FM_FILM_STAGE_LEVELS, FM_FILM_ORDER_TONING, edit_levels);

extern void monochromatic_color_thunk(void);
FM_HOOK_INSN((unsigned int)&scan_serialize_configuration + 0x254, monochromatic_color_thunk, 0xe1a01006);

/* ---- RAW CONVERSION. ---- */

/* MakerNote: (WC + 9) | (MG + 9) << 8, the values the still developed with. */
#define MAKER_SETTING 0x1f02
#define MAKER_ENTRIES_MAX 512

static unsigned int shot_setting(void)
{
    int warm_cool, magenta_green;
    effective(&warm_cool, &magenta_green);
    return (unsigned int)(warm_cool + LIMIT) | (unsigned int)(magenta_green + LIMIT) << 8;
}
X70_SHARED static struct x70_makernote_tag maker_tag = {0, MAKER_SETTING, X70_MAKERNOTE_SHORT, shot_setting};

/* The setting of the last image playback parsed, or -1: RAW CONVERSION
 * opens on the RAF whose header it parsed last. */
static int parsed_setting = -1;
static void read_setting(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result)
{
    (void)tiff;
    (void)parser;
    parsed_setting = x70_makernote_short_value(directory, result, MAKER_SETTING);
}
X70_SHARED static struct x70_makernote_reader maker_reader = {0, read_setting};
static void register_makernote(void)
{
    (void)x70_makernote_add(&maker_tag);
    (void)x70_makernote_read(&maker_reader);
}
FM_ON(FM_BootSettings, register_makernote);

static void raw_open(const struct FM_RawConversionOpened *event)
{
    int warm_cool = (parsed_setting & 0xff) - LIMIT, magenta_green = (parsed_setting >> 8 & 0xff) - LIMIT;
    (void)event;
    if (parsed_setting < 0 || !valid(warm_cool) || !valid(magenta_green))
        warm_cool = magenta_green = 0;
    monochromatic_raw_warm_cool = warm_cool;
    monochromatic_raw_magenta_green = magenta_green;
}
FM_ON(FM_RawConversionOpened, raw_open);

/* RAW CONVERSION: two rows after FILM SIMULATION, or one MONOCHROMATIC COLOR
 * row opening both (FM_MONOCHROMATIC_COLOR_RAW_PAGE, as the X100VI has). */
extern const struct x70_menu_item monochromatic_raw_warm_cool_item, monochromatic_raw_magenta_green_item;
static void changed_raw_warm_cool(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&monochromatic_raw_warm_cool_item);
}
static void changed_raw_magenta_green(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&monochromatic_raw_magenta_green_item);
}
#if FM_MONOCHROMATIC_COLOR_RAW_PAGE
#define RAW_WARM_COOL_LABEL "WARM-COOL"
#define RAW_MAGENTA_GREEN_LABEL "MAGENTA-GREEN"
#else
#define RAW_WARM_COOL_LABEL "MONOCHROME WC"
#define RAW_MAGENTA_GREEN_LABEL "MONOCHROME MG"
#endif
FM_ACTION(monochromatic_raw_warm_cool, .label = RAW_WARM_COOL_LABEL,
          .value = &monochromatic_raw_warm_cool, FM_CHOICES(action_steps),
          .changed = changed_raw_warm_cool);
FM_ACTION(monochromatic_raw_magenta_green, .label = RAW_MAGENTA_GREEN_LABEL,
          .value = &monochromatic_raw_magenta_green, FM_CHOICES(action_steps),
          .changed = changed_raw_magenta_green);
#if FM_MONOCHROMATIC_COLOR_RAW_PAGE
/* One MONOCHROMATIC COLOR row, as the X100VI's RAW CONVERSION has, opening
 * the WARM-COOL and MAGENTA-GREEN rows for the converted shot. */
void MonochromaticColor_rawText(struct FM_Text *out)
{
    int warm_cool = monochromatic_raw_warm_cool, magenta_green = monochromatic_raw_magenta_green;
    out->resource = 0;
    if (!valid(warm_cool) || !valid(magenta_green)) {
        out->utf8[0] = 0;
        return;
    }
    __builtin_strcpy(out->utf8, "WC");
    __builtin_strcat(out->utf8, steps[warm_cool + LIMIT].name);
    __builtin_strcat(out->utf8, " MG");
    __builtin_strcat(out->utf8, steps[magenta_green + LIMIT].name);
}
FM_MENU(monochromatic_raw, PAGE("MONOCHROMATIC COLOR", TEXT(MonochromaticColor_rawText)));
FM_MENU_ATTACH(monochromatic_raw, AFTER(raw_film_simulation));
FM_MENU(monochromatic_raw_warm_cool, VALUE(monochromatic_raw_warm_cool));
FM_MENU_ATTACH(monochromatic_raw_warm_cool, IN(monochromatic_raw), ORDER(1));
FM_MENU(monochromatic_raw_magenta_green, VALUE(monochromatic_raw_magenta_green));
FM_MENU_ATTACH(monochromatic_raw_magenta_green, IN(monochromatic_raw), ORDER(2));
#else
/* Two rows after FILM SIMULATION: a page closing back to RAW CONVERSION
 * leaves its list without input (film-grain's GRAIN EFFECT). */
FM_MENU(monochromatic_raw_warm_cool, VALUE(monochromatic_raw_warm_cool));
FM_MENU_ATTACH(monochromatic_raw_warm_cool, AFTER(raw_film_simulation));
FM_MENU(monochromatic_raw_magenta_green, VALUE(monochromatic_raw_magenta_green));
FM_MENU_ATTACH(monochromatic_raw_magenta_green, AFTER(raw_film_simulation));
#endif
FM_FEATURE("MONOCHROMATIC COLOR");
