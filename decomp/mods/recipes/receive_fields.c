/* RECEIVE BY SOUND: the acoustic receiver's TLV field list (acoustic SPEC
 * section 4) decoded into the recipe file model.
 *
 * key = (type << 6) | id, then the value: type 0 int8, 1 int16 little
 * endian, 2 string (length then UTF-8), 3 reserved. The table below names,
 * for every field of SPEC 4.2, the model member it fills and the struct
 * recipe member that member reaches (the recipe key for the camera's own
 * vocabulary check), with the conversion the SPEC defines:
 *
 *   - an enum is the wire index counted onto the model's UNSET value;
 *   - HIGHLIGHT/SHADOW are half stops (value x 2);
 *   - DYNAMIC RANGE is dr100/dr200/dr400/auto -> the file's 1/2/3/0;
 *   - WHITE BALANCE is the enum index itself;
 *   - the film index names the SPEC 4.3 table's film; field 0xb2 carries a
 *     film the table does not name (an SD-card film) as its name.
 *
 * A field the body cannot hold is skipped, never rounded (the weak
 * recipes_receive_fields_body_accepts hook carries the camera's own
 * vocabulary), and so is an unknown id or a known id of the wrong wire type.
 * The file model is lib/settings' generated recipe codec, so this file has no
 * camera or card dependency and the host check covers it. */
#if (!defined(A7_CARD_TARGET) || defined(XPP_RECIPES_FILES)) && \
    (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
#include <string.h>
#include "recipes.h"
#include "receive_fields.h"
#include "../lib/settings/generated/recipe.h"
#include "custom_settings_xpp.generated.h"
#include "x70_json.h"

enum {
    RECEIVE_TEXT = 4096,          /* one v2 recipe file, matching RX_TEXT */
    RECEIVE_ROWS_MAX = 48,
    RECEIVE_ROW_TEXT = 48,
    RECEIVE_NAME_MAX = 63,        /* as RECIPES_NAME_MAX */
    NO_RECIPE_KEY = 255,
    NO_CUSTOM_VALUE = 0xff,
};

/* SPEC 4.3: the film table, index = wire value. */
static const char *const films[] = {
    "Provia", "Velvia", "Astia", "Classic Chrome", "PRO Neg. Hi", "PRO Neg. Std",
    "Classic Negative", "Eterna", "Eterna Bleach Bypass", "Nostalgic Negative",
    "Reala Ace", "Acros", "Acros Yellow", "Acros Red", "Acros Green",
    "Monochrome", "Monochrome Yellow", "Monochrome Red", "Monochrome Green", "Sepia",
};
#define FILM_COUNT (sizeof films / sizeof films[0])
/* SPEC 4.4, in wire order: the review's captions. */
static const char *const names_dr[] = {"DR100", "DR200", "DR400", "AUTO"};
static const char *const names_wb[] = {
    "AUTO", "DAYLIGHT", "SHADE", "FLUORESCENT 1", "FLUORESCENT 2", "FLUORESCENT 3",
    "INCANDESCENT", "UNDERWATER", "CUSTOM 1", "CUSTOM 2", "KELVIN",
    "AUTO WHITE PRIORITY", "AUTO AMBIENCE PRIORITY", "CUSTOM 3",
};
static const char *const names_off_weak_strong[] = {"OFF", "WEAK", "STRONG"};
static const char *const names_grain_roughness[] = {"OFF", "WEAK", "STRONG", "AUTO"};
static const char *const names_light_leaks_level[] = {"OFF", "LOW", "MEDIUM", "HIGH"};
static const char *const names_vignette[] = {"OFF", "WEAK", "MEDIUM", "STRONG"};
static const char *const names_split_color[] = {
    "NONE", "RED", "ORANGE", "YELLOW", "GREEN", "CYAN", "BLUE", "VIOLET", "MAGENTA",
};
static const char *const names_iso[] = {
    "AUTO 1", "AUTO 2", "AUTO 3",
    "100", "125", "160", "200", "250", "320", "400", "500", "640", "800",
    "1000", "1250", "1600", "2000", "2500", "3200", "4000", "5000", "6400",
    "8000", "10000", "12800", "25600", "51200",
};
static const char *const names_grain_size[] = {"SMALL", "LARGE"};
static const char *const names_dr_priority[] = {"OFF", "AUTO", "WEAK", "STRONG"};
static const char *const names_on_off[] = {"OFF", "ON"};
static const char *const names_halation_strength[] = {"OFF", "WEAK", "MEDIUM", "STRONG", "ULTRA"};
static const char *const names_halation_color[] = {"WARM", "NEUTRAL", "RED"};
static const char *const names_halation_size[] = {"REALISTIC", "MEDIUM", "LARGE"};
static const char *const names_leaks_color[] = {"WARM", "RED", "RAINBOW"};
static const char *const names_border_style[] = {"NEGATIVE", "SLIDE", "INSTANT", "THIN", "CONVERSION"};
static const char *const names_date_style[] = {"ORANGE", "WHITE", "YELLOW"};
static const char *const names_date_format[] = {"YEAR/MONTH/DAY", "DAY/MONTH/YEAR", "MONTH/DAY/YEAR", "TIME"};
static const char *const names_date_corner[] = {"RIGHT", "LEFT"};
static const char *const names_photometry[] = {
    "MULTI", "SPOT", "AVERAGE", "CENTER WEIGHTED", "HIGHLIGHT", "RAW HIGHLIGHT",
};

enum receive_kind { RK_INT, RK_HALF, RK_ENUM, RK_ISO, RK_FILM, RK_TEXT };

/* One SPEC field: its key byte and id, how its value reaches the model, and
 * the struct recipe target (the recipe key, NO_RECIPE_KEY where the record
 * is a film, text or custom setting). `first` is the model's value for wire
 * index 0 (every generated enum is UNSET = 0, then the table). `custom` is
 * the fm_custom_value_id a custom setting's field carries. */
struct receive_field {
    unsigned char key, kind, first, recipe;
    unsigned char capacity, custom;
    short minimum, maximum;
    unsigned short offset;
    unsigned char width;      /* sizeof of the target member: enums follow the target's enum size */
    const char *const *names;
    const char *label;
    const char *json_key;     /* the member's key in a recipe JSON document */
};
/* RK_INT takes both wire widths: an int8 cannot leave +-127, and an int16
 * field of the SPEC (wb_kelvin, iso, the AUTO ISO presets) is compared below. */
#define RF_INT(key, member, recipe_key, json_key, label) \
    {key, RK_INT, 0, recipe_key, 0, NO_CUSTOM_VALUE, -32768, 32767, \
     __builtin_offsetof(settings_recipe_t, member), \
     (unsigned char)sizeof(((settings_recipe_t *)0)->member), 0, label, json_key}
#define RF_ENUM(key, member, table, recipe_key, custom, json_key, label) \
    {key, RK_ENUM, 1, recipe_key, 0, custom, 0, \
     (signed char)(sizeof table / sizeof table[0] - 1), \
     __builtin_offsetof(settings_recipe_t, member), \
     (unsigned char)sizeof(((settings_recipe_t *)0)->member), table, label, json_key}
/* Boolean fields in schema v2 are plain bool (0/1), not UNSET-prefixed enums. */
#define RF_BOOL(key, member, custom, json_key, label) \
    {key, RK_ENUM, 0, NO_RECIPE_KEY, 0, custom, 0, 1, \
     __builtin_offsetof(settings_recipe_t, member), \
     (unsigned char)sizeof(((settings_recipe_t *)0)->member), names_on_off, label, json_key}
#define RF_HALF(key, member, recipe_key, json_key, label) \
    {key, RK_HALF, 0, recipe_key, 0, NO_CUSTOM_VALUE, -128, 127, \
     __builtin_offsetof(settings_recipe_t, member), \
     (unsigned char)sizeof(((settings_recipe_t *)0)->member), 0, label, json_key}
/* ISO: the wire has -1..-3 for AUTO 1..3 or the ISO number, the model an enum. */
#define RF_ISO(key, member, recipe_key, json_key, label) \
    {key, RK_ISO, 1, recipe_key, 0, NO_CUSTOM_VALUE, -32768, 32767, \
     __builtin_offsetof(settings_recipe_t, member), \
     (unsigned char)sizeof(((settings_recipe_t *)0)->member), names_iso, label, json_key}
#define RF_TEXT(key, member, json_key, label) \
    {key, RK_TEXT, 0, NO_RECIPE_KEY, \
     (unsigned char)sizeof(((settings_recipe_t *)0)->member), NO_CUSTOM_VALUE, 0, 0, \
     __builtin_offsetof(settings_recipe_t, member), 0, 0, label, json_key}

/* SPEC 4.2, in id order (the review lists the named ones in this order). */
static const struct receive_field fields[] = {
    {0x01, RK_FILM, 0, NO_RECIPE_KEY, (unsigned char)FILM_COUNT, NO_CUSTOM_VALUE, 0,
     (signed char)(FILM_COUNT - 1u), __builtin_offsetof(settings_recipe_t, film_simulation),
     (unsigned char)sizeof(((settings_recipe_t *)0)->film_simulation), 0, "FILM",
     "film_simulation"},
    RF_ENUM(0x02, dynamic_range, names_dr, RECIPE_DR, NO_CUSTOM_VALUE, "dynamic_range", "DR"),
    RF_ENUM(0x03, white_balance.mode, names_wb, RECIPE_WB, NO_CUSTOM_VALUE, "white_balance.mode", "WB"),
    RF_INT(0x44, white_balance.kelvin, RECIPE_KELVIN, "white_balance.kelvin", "KELVIN"),
    RF_INT(0x05, white_balance.shift_red, RECIPE_RED, "white_balance.shift_red", "WB R"),
    RF_INT(0x06, white_balance.shift_blue, RECIPE_BLUE, "white_balance.shift_blue", "WB B"),
    RF_HALF(0x07, highlight, RECIPE_HIGHLIGHT, "highlight", "HIGHLIGHT"),
    RF_HALF(0x08, shadow, RECIPE_SHADOW, "shadow", "SHADOW"),
    RF_INT(0x09, color, RECIPE_COLOR, "color", "COLOR"),
    RF_INT(0x0a, sharpness, RECIPE_SHARPNESS, "sharpness", "SHARPNESS"),
    RF_INT(0x0b, noise_reduction, RECIPE_NR, "noise_reduction", "NR"),
    RF_INT(0x0c, clarity, NO_RECIPE_KEY, "clarity", "CLARITY"),
    RF_ENUM(0x0d, grain.roughness, names_grain_roughness, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "grain.roughness", "GRAIN"),
    RF_ENUM(0x0e, grain.size, names_grain_size, NO_RECIPE_KEY, NO_CUSTOM_VALUE, "grain.size", "GRAIN SIZE"),
    RF_ENUM(0x0f, color_chrome_effect, names_off_weak_strong, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_COLOR_CHROME_EFFECT, "color_chrome_effect", "CHROME"),
    RF_ENUM(0x10, color_chrome_fx_blue, names_off_weak_strong, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_COLOR_CHROME_FX_BLUE, "color_chrome_fx_blue", "CHROME BLUE"),
    RF_ENUM(0x11, d_range_priority, names_dr_priority, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_D_RANGE_PRIORITY, "d_range_priority", "D RANGE PRIORITY"),
    RF_ISO(0x52, shooting.iso, RECIPE_ISO, "shooting.iso", "ISO"),
    RF_INT(0x13, shooting.exposure_compensation, RECIPE_EV,
           "shooting.exposure_compensation", "EV"),
    RF_INT(0x54, shooting.auto_iso.preset_1.base, RECIPE_AUTO1_BASE, "shooting.auto_iso.preset_1.base", "AUTO1 BASE"),
    RF_INT(0x55, shooting.auto_iso.preset_1.maximum, RECIPE_AUTO1_MAX, "shooting.auto_iso.preset_1.maximum", "AUTO1 MAX"),
    RF_INT(0x56, shooting.auto_iso.preset_1.min_shutter_denominator, RECIPE_AUTO1_SHUTTER,
           "shooting.auto_iso.preset_1.min_shutter_denominator", "AUTO1 SHUTTER"),
    RF_INT(0x57, shooting.auto_iso.preset_2.base, RECIPE_AUTO2_BASE, "shooting.auto_iso.preset_2.base", "AUTO2 BASE"),
    RF_INT(0x58, shooting.auto_iso.preset_2.maximum, RECIPE_AUTO2_MAX, "shooting.auto_iso.preset_2.maximum", "AUTO2 MAX"),
    RF_INT(0x59, shooting.auto_iso.preset_2.min_shutter_denominator, RECIPE_AUTO2_SHUTTER,
           "shooting.auto_iso.preset_2.min_shutter_denominator", "AUTO2 SHUTTER"),
    RF_INT(0x5a, shooting.auto_iso.preset_3.base, RECIPE_AUTO3_BASE, "shooting.auto_iso.preset_3.base", "AUTO3 BASE"),
    RF_INT(0x5b, shooting.auto_iso.preset_3.maximum, RECIPE_AUTO3_MAX, "shooting.auto_iso.preset_3.maximum", "AUTO3 MAX"),
    RF_INT(0x5c, shooting.auto_iso.preset_3.min_shutter_denominator, RECIPE_AUTO3_SHUTTER,
           "shooting.auto_iso.preset_3.min_shutter_denominator", "AUTO3 SHUTTER"),
    RF_ENUM(0x1d, shooting.photometry, names_photometry, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_SHOOTING_PHOTOMETRY, "shooting.photometry", "PHOTOMETRY"),
    RF_ENUM(0x1e, halation.strength, names_halation_strength, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_HALATION_STRENGTH, "halation.strength", "HALATION"),
    RF_ENUM(0x1f, halation.color, names_halation_color, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_HALATION_COLOR, "halation.color", "HALATION COLOR"),
    RF_ENUM(0x20, halation.size, names_halation_size, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_HALATION_SIZE, "halation.size", "HALATION SIZE"),
    RF_ENUM(0x21, light_leaks.level, names_light_leaks_level, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_LIGHT_LEAKS_LEVEL, "light_leaks.level", "LIGHT LEAKS"),
    RF_ENUM(0x22, light_leaks.color, names_leaks_color, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_LIGHT_LEAKS_COLOR, "light_leaks.color", "LEAK COLOR"),
    RF_BOOL(0x23, light_leaks.expired, FM_CUSTOM_VALUE_LIGHT_LEAKS_EXPIRED,
            "light_leaks.expired", "LEAK EXPIRED"),
    RF_BOOL(0x24, film_borders.enabled, FM_CUSTOM_VALUE_FILM_BORDERS_ENABLED,
            "film_borders.enabled", "FILM BORDERS"),
    RF_ENUM(0x25, film_borders.style, names_border_style, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_FILM_BORDERS_STYLE, "film_borders.style", "BORDER STYLE"),
    RF_BOOL(0x26, negative, FM_CUSTOM_VALUE_NEGATIVE, "negative", "NEGATIVE"),
    RF_BOOL(0x27, date_stamp.enabled, FM_CUSTOM_VALUE_DATE_STAMP_ENABLED,
            "date_stamp.enabled", "DATE STAMP"),
    RF_ENUM(0x28, date_stamp.style, names_date_style, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_DATE_STAMP_STYLE, "date_stamp.style", "DATE STYLE"),
    RF_ENUM(0x29, date_stamp.format, names_date_format, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_DATE_STAMP_FORMAT, "date_stamp.format", "DATE FORMAT"),
    RF_ENUM(0x2a, date_stamp.corner, names_date_corner, NO_RECIPE_KEY,
            FM_CUSTOM_VALUE_DATE_STAMP_CORNER, "date_stamp.corner", "DATE CORNER"),
    /* Schema v2 document-only fields (key 0: matched by JSON path, not TLV). */
    RF_ENUM(0x00, vignette, names_vignette, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "vignette", "VIGNETTE"),
    RF_ENUM(0x00, highlight_rolloff, names_vignette, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "highlight_rolloff", "ROLLOFF"),
    RF_INT(0x00, monochromatic_color.warm_cool, NO_RECIPE_KEY,
           "monochromatic_color.warm_cool", "MONO WC"),
    RF_INT(0x00, monochromatic_color.magenta_green, NO_RECIPE_KEY,
           "monochromatic_color.magenta_green", "MONO MG"),
    RF_ENUM(0x00, split_toning.shadows_color, names_split_color, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "split_toning.shadows_color", "SHADOW COLOR"),
    RF_ENUM(0x00, split_toning.shadows_strength, names_off_weak_strong, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "split_toning.shadows_strength", "SHADOW TONE"),
    RF_ENUM(0x00, split_toning.highlights_color, names_split_color, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "split_toning.highlights_color", "HIGHLIGHT COLOR"),
    RF_ENUM(0x00, split_toning.highlights_strength, names_off_weak_strong, NO_RECIPE_KEY, NO_CUSTOM_VALUE,
            "split_toning.highlights_strength", "HIGHLIGHT TONE"),
    RF_INT(0x00, split_toning.balance, NO_RECIPE_KEY,
           "split_toning.balance", "SPLIT BALANCE"),
    RF_TEXT(0xb0, name, "name", "NAME"),
    RF_TEXT(0xb1, author, "author", "AUTHOR"),
    /* A film the table does not name (an SD-card film) is sent as text. In a
     * document both film fields are film_simulation; the film row covers it. */
    RF_TEXT(0xb2, film_simulation, "film_simulation", "FILM"),
    RF_TEXT(0xb5, description, "description", "DESCRIPTION"),
};
#define FIELD_COUNT (sizeof fields / sizeof fields[0])

static settings_recipe_t model;
static unsigned char named[FIELD_COUNT];
static char row_labels[RECEIVE_ROWS_MAX][RECEIVE_ROW_TEXT];
static char row_values[RECEIVE_ROWS_MAX][RECEIVE_ROW_TEXT];
static unsigned int row_count;
static char review_name[RECEIVE_NAME_MAX + 1];

/* A model member read and written at its own width: the target's enum size
 * is the compiler's (1, 2 or 4 bytes under -fshort-enums), not the host's. */
static long member_read(const settings_recipe_t *v, const struct receive_field *f,
                        int is_signed)
{
    const unsigned char *p = (const unsigned char *)v + f->offset;
    unsigned long raw = 0;
    unsigned int i;
    for (i = 0; i < f->width; ++i) raw |= (unsigned long)p[i] << (8 * i);
    if (is_signed && f->width < sizeof(long)) {
        const unsigned long sign = 1ul << (8 * f->width - 1);
        if (raw & sign) raw -= 1ul << (8 * f->width);
    }
    return (long)raw;
}

static void member_write(settings_recipe_t *v, const struct receive_field *f, long value)
{
    unsigned char *p = (unsigned char *)v + f->offset;
    unsigned long raw = (unsigned long)value;
    unsigned int i;
    for (i = 0; i < f->width; ++i) p[i] = (unsigned char)(raw >> (8 * i));
}

static double double_read(const settings_recipe_t *v, const struct receive_field *f)
{
    double out = 0.0;
    memcpy(&out, (const char *)v + f->offset, sizeof out);
    return out;
}

static const char *text_member(const settings_recipe_t *v, unsigned short offset)
{
    return (const char *)v + offset;
}

static void copy_text(char *out, unsigned int capacity, const char *in, unsigned int length)
{
    if (!capacity) return;
    if (length > capacity - 1u) length = capacity - 1u;
    memcpy(out, in, length);
    out[length] = 0;
}

static void copy_member(char *out, unsigned int capacity, const char *in)
{
    copy_text(out, capacity, in, (unsigned int)strlen(in));
}

static const struct receive_field *field_for_key(unsigned int key)
{
    unsigned int i;
    if (!key) return 0;
    for (i = 0; i < FIELD_COUNT; ++i)
        if (fields[i].key == key) return &fields[i];
    return 0;
}

static const struct receive_field *field_for_id(unsigned int id)
{
    unsigned int i;
    if (!id) return 0;
    for (i = 0; i < FIELD_COUNT; ++i)
        if (fields[i].key && (fields[i].key & 63u) == id) return &fields[i];
    return 0;
}

int recipes_receive_fields_value(unsigned char id, int wire, int *key, int *value)
{
    unsigned int i;
    for (i = 0; i < FIELD_COUNT; ++i) {
        const struct receive_field *f = &fields[i];
        if (!f->key || (f->key & 63u) != id) continue;
        if (f->recipe == NO_RECIPE_KEY) return 0;
        *key = f->recipe;
        if (id == 2) {                   /* DYNAMIC RANGE: dr100/200/400/auto -> 1/2/3/0 */
            static const int dr[] = {1, 2, 3, 0};
            if (wire < 0 || wire > 3) return 0;
            *value = dr[wire];
            return 1;
        }
        if (id == 7 || id == 8) {        /* HIGHLIGHT/SHADOW: half units -> whole stops */
            *value = wire < 0 ? -((-wire) / 2) : wire / 2;
            return 1;
        }
        *value = wire;
        return 1;
    }
    return 0;
}

/* The body's own limits for a value (the camera's vocabulary), when one is
 * linked; a custom setting's enum range else. */
static int body_accepts(const struct receive_field *f, int wire)
{
    const unsigned int id = f->key & 63u;
    if (recipes_receive_fields_body_accepts &&
        !recipes_receive_fields_body_accepts((unsigned char)id, wire)) return 0;
    if (f->custom != NO_CUSTOM_VALUE) {
        const struct fm_custom_value_format *format = &fm_custom_value_formats[f->custom];
        if (wire < format->minimum || wire > format->maximum) return 0;
    }
    return 1;
}

/* The names_iso index of a wire ISO, or -1 when the recipe format has no such ISO. */
static int iso_index(int wire)
{
    int i;
    if (wire < 0) return wire >= -3 ? -wire - 1 : -1;
    for (i = 3; i < (int)(sizeof names_iso / sizeof names_iso[0]); ++i) {
        const char *digit = names_iso[i];
        int number = 0;
        while (*digit) number = number * 10 + (*digit++ - '0');
        if (number == wire) return i;
    }
    return -1;
}

static void set_field(const struct receive_field *f, int wire, const char *text,
                      unsigned int length)
{
    switch (f->kind) {
    case RK_FILM:
        copy_member((char *)&model + f->offset, f->capacity, films[wire]);
        break;
    case RK_TEXT:
        copy_text((char *)&model + f->offset, f->capacity, text, length);
        break;
    case RK_ENUM:
        /* TLV wire 0x21 (light_leaks): 0=off, 1=weak(low), 2=strong(high), 3=medium. */
        if (f->key == 0x21) {
            static const unsigned char leak_map[4] = {0, 1, 3, 2};
            member_write(&model, f, f->first + (wire >= 0 && wire < 4 ? leak_map[wire] : 0));
        } else {
            member_write(&model, f, f->first + wire);
        }
        break;
    case RK_ISO:
        member_write(&model, f, f->first + iso_index(wire));
        break;
    case RK_HALF: {
        const double stops = wire / 2.0;
        memcpy((char *)&model + f->offset, &stops, sizeof stops);
        break;
    }
    default:
        member_write(&model, f, wire);
        break;
    }
}

static int32_t read_int(const unsigned char *p, unsigned int width)
{
    unsigned int i;
    unsigned long raw = 0;
    for (i = 0; i < width; ++i) raw |= (unsigned long)p[i] << (8 * i);
    if (width == 1) return (int32_t)(signed char)raw;
    return (int32_t)(short)raw;
}

/* One number for a review value: signed, or with the plus a shift shows. */
static void format_int(char *out, unsigned int capacity, int value, int with_plus)
{
    char digits[12];
    unsigned int at = 0, count = 0;
    unsigned int magnitude = value < 0 ? (unsigned int)-value : (unsigned int)value;
    do { digits[count++] = (char)('0' + magnitude % 10); magnitude /= 10; }
    while (magnitude && count < sizeof digits - 1u);
    if (!capacity) return;
    if (value < 0) { if (at + 1u < capacity) out[at++] = '-'; }
    else if (with_plus && value > 0) { if (at + 1u < capacity) out[at++] = '+'; }
    while (count && at + 1u < capacity) out[at++] = digits[--count];
    out[at] = 0;
}

/* A half-unit value as stops: 0, +0.5, -1.5 ... */
static void format_half(char *out, unsigned int capacity, int halves)
{
    unsigned int at = 0;
    int magnitude = halves < 0 ? -halves : halves;
    if (!capacity) return;
    if (halves < 0) { if (at + 1u < capacity) out[at++] = '-'; }
    else if (halves > 0) { if (at + 1u < capacity) out[at++] = '+'; }
    if (at + 1u < capacity) out[at++] = (char)('0' + (magnitude / 2) % 10);
    if (magnitude % 2 && at + 2u < capacity) { out[at++] = '.'; out[at++] = '5'; }
    out[at] = 0;
}

/* One review row: the field's caption and the value as the payload named it. */
static void row_text(unsigned int row, const struct receive_field *f)
{
    copy_member(row_labels[row], RECEIVE_ROW_TEXT, f->label);
    switch (f->kind) {
    case RK_FILM:
    case RK_TEXT:
        copy_member(row_values[row], RECEIVE_ROW_TEXT, text_member(&model, f->offset));
        break;
    case RK_HALF: {
        const double stops = double_read(&model, f);
        format_half(row_values[row], RECEIVE_ROW_TEXT,
                    (int)(stops * 2.0 + (stops < 0.0 ? -0.5 : 0.5)));
        break;
    }
    case RK_ISO: {
        const long index = member_read(&model, f, 0) - f->first;
        copy_member(row_values[row], RECEIVE_ROW_TEXT,
                    index >= 0 && index < (long)(sizeof names_iso / sizeof names_iso[0])
                        ? names_iso[index] : "");
        break;
    }
    default: {
        const long value = member_read(&model, f, f->kind == RK_INT);
        const long wire = value - f->first;
        if (f->names && wire >= 0 && wire <= f->maximum)
            copy_member(row_values[row], RECEIVE_ROW_TEXT, f->names[wire]);
        else
            format_int(row_values[row], RECEIVE_ROW_TEXT, (int)value,
                       f->key == 0x13 || f->key == 0x05 || f->key == 0x06 ||
                       !strcmp(f->json_key, "monochromatic_color.warm_cool") ||
                       !strcmp(f->json_key, "monochromatic_color.magenta_green") ||
                       !strcmp(f->json_key, "split_toning.balance"));
        break;
    }
    }
}

/* The review's rows, in SPEC order, and the name they were reviewed under. */
static void finish_review(void)
{
    unsigned int i;
    row_count = 0;
    for (i = 0; i < FIELD_COUNT && row_count < RECEIVE_ROWS_MAX; ++i) {
        if (!named[i]) continue;
        row_text(row_count, &fields[i]);
        ++row_count;
    }
    {
        const char *name = text_member(&model, field_for_id(0x30)->offset);
        while (*name == ' ') ++name;
        copy_member(review_name, sizeof review_name, *name ? name : "RECEIVED RECIPE");
    }
}

#ifndef X70_SETTINGS_PROCESSOR
#define X70_SETTINGS_PROCESSOR "xprocessor-pro"
#endif

static char effective_document[RECEIVE_TEXT];
static int effective_length;

static int document_decode_step(const char *text, int text_length, void *result)
{
    return json_parse_settings_recipe_with_len(text, (unsigned int)text_length, result) ? -22 : 0;
}

/* A recipe JSON document into `model`, resolved for this processor as the
 * catalog resolves it (the catalog's resolve_step/parse_recipe path). */
static int parse_document(const char *document, int length)
{
    int n;
    if (!document || length <= 0 || length >= RECEIVE_TEXT) return -22;
    n = x70_json_resolve(document, length, X70_SETTINGS_PROCESSOR,
                         effective_document, sizeof effective_document);
    if (n <= 0) return -22;
    effective_length = n;
    if (json_parse_settings_recipe_with_len(effective_document, (size_t)n, &model))
        return x70_json_decode_fields(effective_document, n,
                                      json_settings_recipe_field,
                                      document_decode_step, &model) ? -22 : 0;
    return 0;
}

/* SPEC 4.1/4.7: version byte, then type/id keys and their values. */
int recipes_receive_fields_decode(const unsigned char *payload, unsigned int length)
{
    unsigned int at = 1, i;
    if (!payload || !length || payload[0] != 0x01) return -22;
    json_defaults_settings_recipe(&model);
    memset(named, 0, sizeof named);
    row_count = 0;
    review_name[0] = 0;
    while (at < length) {
        const unsigned int key = payload[at++];
        const unsigned int type = key >> 6;
        const struct receive_field *f;
        const char *text = 0;
        unsigned int text_length = 0;
        int wire = 0;
        if (type == 3) return -22;                     /* reserved: cannot be skipped */
        if (type == 2) {
            if (at >= length) return -22;
            text_length = payload[at++];
            if (text_length > length - at) return -22;
            text = (const char *)payload + at;
            at += text_length;
        } else if (type == 1) {
            if (length - at < 2) return -22;
            wire = read_int(payload + at, 2);
            at += 2;
        } else {
            if (at >= length) return -22;
            wire = read_int(payload + at, 1);
            at += 1;
        }
        f = field_for_key(key);
        if (!f) continue;                              /* an unknown field: skipped */
        if (f->kind == RK_TEXT ? type != 2 : type == 2) continue;   /* wrong wire type */
        if (f->kind != RK_TEXT && (wire < f->minimum || wire > f->maximum)) continue;
        if (f->kind == RK_ISO && iso_index(wire) < 0) continue;
        if (!body_accepts(f, wire)) continue;
        set_field(f, wire, text, text_length);
        named[(unsigned int)(f - fields)] = 1;
    }
    for (i = 0; i < FIELD_COUNT; ++i) if (named[i]) break;
    if (i == FIELD_COUNT) return -22;
    finish_review();
    return 0;
}

/* A JSON document's review: the fields its keys name (the film text field
 * shares film_simulation with the film field, whose row covers it). */
int recipes_receive_fields_decode_document(const char *document, int length)
{
    const char *paths[FIELD_COUNT];
    int status[FIELD_COUNT], start[FIELD_COUNT], size[FIELD_COUNT];
    unsigned int i;
    if (parse_document(document, length) < 0) return -22;
    memset(named, 0, sizeof named);
    for (i = 0; i < FIELD_COUNT; ++i) paths[i] = fields[i].json_key;
    if (x70_json_sections(effective_document, effective_length,
                          paths, (int)FIELD_COUNT, status, start, size))
        return -22;
    for (i = 0; i < FIELD_COUNT; ++i) {
        if (status[i] != 1) continue;
        /* The film-by-name text field shares film_simulation with the film
         * field above it, whose row covers it. */
        if (fields[i].kind == RK_TEXT && fields[i].offset ==
            __builtin_offsetof(settings_recipe_t, film_simulation))
            continue;
        named[i] = 1;
    }
    for (i = 0; i < FIELD_COUNT; ++i) if (named[i]) break;
    if (i == FIELD_COUNT) return -22;
    finish_review();
    return 0;
}

/* The reviewed model again, parsed from the document the field decode
 * wrote: same named fields (the writer omits members equal to their
 * defaults, whose rows the review already keeps), rows from the parsed
 * model. */
int recipes_receive_fields_rows_from_document(const char *document, int length)
{
    if (parse_document(document, length) < 0) return -22;
    finish_review();
    return 0;
}

/* ISO, the AUTO ISO presets and exposure compensation apply only when the
 * document names them (xpp/catalog.c find_named), but the writer leaves out
 * every member equal to its default. These fields are the ones the payload
 * named with such a value; put them back so the import keeps them. */
static int exposure_key(const char *key)
{
    return !strcmp(key, "shooting.iso") || !strcmp(key, "shooting.exposure_compensation") ||
           !strncmp(key, "shooting.auto_iso.", 18);
}

/* Inserts `text` at `at`: the new length, or -22 when it does not fit. */
static int insert_text(char *out, int n, unsigned int capacity, int at, const char *text)
{
    const int add = (int)strlen(text);
    if (n + add + 1 > (int)capacity) return -22;
    memmove(out + at + add, out + at, (size_t)(n - at + 1));
    memcpy(out + at, text, (size_t)add);
    return n + add;
}

static char *append_text(char *p, const char *text, unsigned int length)
{
    memcpy(p, text, length);
    return p + length;
}

/* A named exposure field's value as the recipe file writes it. */
static char *append_value(char *p, const struct receive_field *f)
{
    char digits[12];
    if (f->kind == RK_ISO) {
        const long index = member_read(&model, f, 0) - f->first;
        *p++ = '"';
        if (index < 3) {
            p = append_text(p, "auto_", 5);
            *p++ = (char)('1' + index);
        } else {
            p = append_text(p, names_iso[index], (unsigned int)strlen(names_iso[index]));
        }
        *p++ = '"';
        return p;
    }
    format_int(digits, sizeof digits, (int)member_read(&model, f, 1), 0);
    return append_text(p, digits, (unsigned int)strlen(digits));
}

static int keep_named_exposure(char *out, int n, unsigned int capacity)
{
    unsigned int i;
    for (i = 0; i < FIELD_COUNT && n > 0; ++i) {
        const struct receive_field *f = &fields[i];
        const char *key = f->json_key, *rest = key, *dot;
        const char *path = key;
        /* The longest key's names, quotes, colons and braces, and a value. */
        char object[64], text[128], *p = text;
        int status, start, size, at, depth = 0;
        if (!named[i] || !key || !exposure_key(key)) continue;
        if (strlen(key) >= sizeof object) return -22;
        if (x70_json_sections(out, n, &path, 1, &status, &start, &size) || status < 0) return -22;
        if (status == 1) continue;
        /* Into the innermost object the document already has, before its closing brace. */
        at = n - 1;
        while (at > 0 && out[at] != '}') --at;
        path = object;
        for (dot = strchr(key, '.'); dot; dot = strchr(dot + 1, '.')) {
            copy_text(object, sizeof object, key, (unsigned int)(dot - key));
            if (x70_json_sections(out, n, &path, 1, &status, &start, &size) || status < 0)
                return -22;
            if (status != 1) break;
            at = start + size - 1;
            rest = dot + 1;
        }
        if (out[at - 1] != '{') *p++ = ',';
        for (;;) {
            dot = strchr(rest, '.');
            *p++ = '"';
            p = append_text(p, rest, dot ? (unsigned int)(dot - rest) : (unsigned int)strlen(rest));
            p = append_text(p, "\":", 2);
            if (!dot) break;
            *p++ = '{';
            ++depth;
            rest = dot + 1;
        }
        p = append_value(p, f);
        while (depth--) *p++ = '}';
        *p = 0;
        n = insert_text(out, n, capacity, at, text);
    }
    return n;
}

int recipes_receive_fields_document(char *out, unsigned int capacity)
{
    int n = json_write_settings_recipe(&model, out, (int)capacity);
    if (n < 0) return -22;
    n = keep_named_exposure(out, n, capacity);
    return n < 0 ? -22 : n;
}

int recipes_receive_fields_document_flat(char *out, unsigned int capacity)
{
    if (model.highlight > 2.0) model.highlight = 2.0;
    if (model.highlight < -2.0) model.highlight = -2.0;
    if (model.shadow > 2.0) model.shadow = 2.0;
    if (model.shadow < -2.0) model.shadow = -2.0;
    model.highlight = (double)((int)model.highlight);
    model.shadow = (double)((int)model.shadow);
    if (model.color > 2) model.color = 2;
    if (model.color < -2) model.color = -2;
    return recipes_receive_fields_document(out, capacity);
}

const char *recipes_receive_fields_name(void) { return review_name; }

unsigned int recipes_receive_fields_rows(void) { return row_count; }

int recipes_receive_fields_row(unsigned int index, char *label, unsigned int label_capacity,
                               char *value, unsigned int value_capacity)
{
    if (index >= row_count) return 0;
    copy_member(label, label_capacity, row_labels[index]);
    copy_member(value, value_capacity, row_values[index]);
    return 1;
}

#endif
