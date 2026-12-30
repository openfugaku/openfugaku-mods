#ifndef FM_HALATION_SETTINGS_H
#define FM_HALATION_SETTINGS_H

#include "fm_still_light.h"
#include "fm_json_choices.h"
#include "x70_halation_setting.h"
#include "x70_json.h"
#include "x70_settings.h"

/* The user's choices, as lib/halation numbers them. Where the pass draws red
 * discs, those follow the last strength. */
enum {
    HALATION_RED_LIGHT = X70_HALO_STRENGTHS,
    HALATION_RED_MEDIUM,
    HALATION_RED_STRONG,
    HALATION_STRENGTHS = X70_HALO_STRENGTHS + (FM_STILL_LIGHT_DISCS ? 3 : 0),
};

FM_NATIVE_SETTINGS_SHARED volatile int halation_strength = FM_HALO_STRENGTH;
FM_NATIVE_SETTINGS_SHARED volatile int halation_color = FM_HALO_COLOR;
FM_NATIVE_SETTINGS_SHARED volatile int halation_size = FM_HALO_SIZE;
#if FM_HALATION_HALF
/* FAST composites one glow value per 2 x 2 block and drops its faintest
 * codes; BEST (stored "full") draws every pixel and every code. */
enum { HALATION_FAST, HALATION_FULL };
FM_NATIVE_SETTINGS_SHARED volatile int halation_speed;
#endif

static const char *const stored_strengths[] = {
    "off", "weak", "medium", "strong", "ultra",
#if FM_STILL_LIGHT_DISCS
    "red-light", "red-medium", "red-strong",
#endif
};
/* Every body reads and writes every color and size. A body whose light does
 * not draw SOURCE or ULTRA (lib/halation's own) takes the nearest look when
 * the section is read: a file from an X-Pro3 is read, not refused. */
static const char *const stored_colors[X70_HALO_ALL_COLORS] = {"warm", "neutral", "red", "source"};
static const char *const stored_sizes[X70_HALO_ALL_SIZES] = {"realistic", "medium", "large", "ultra"};
#if FM_HALATION_HALF
static const char *const stored_speeds[] = {"fast", "full"};
#endif

static const struct FM_JsonChoice halation_fields[] = {
    {"strength", stored_strengths, HALATION_STRENGTHS, X70_HALO_OFF, 0},
    {"color", stored_colors, X70_HALO_ALL_COLORS, X70_HALO_WARM, 0},
    {"size", stored_sizes, X70_HALO_ALL_SIZES, X70_HALO_SIZE_REALISTIC, 0},
#if FM_HALATION_HALF
    {"speed", stored_speeds, 2, HALATION_FAST, 0},
#endif
};
enum { HALATION_FIELDS = sizeof halation_fields / sizeof halation_fields[0], HALATION_TOKENS = 1 + 2 * HALATION_FIELDS };

/* After every change of the choices, from any task. */
static void halation_chosen(void);

/* The whole section is checked before any choice changes under a shot. */
static int halation_decode(const char *text, int length)
{
    jsmntok_t tokens[HALATION_TOKENS];
    struct x70_json json;
    int values[HALATION_FIELDS];
    if (x70_json_parse(&json, text, length, tokens, HALATION_TOKENS) ||
        FM_JsonReadChoices(&json, halation_fields, HALATION_FIELDS, values))
        return -22;
    halation_strength = values[0];
    halation_color = FM_STILL_LIGHT_GLOW ? values[1] : x70_halo_drawn_color(values[1]);
    halation_size = FM_STILL_LIGHT_GLOW ? values[2] : x70_halo_drawn_size(values[2]);
#if FM_HALATION_HALF
    halation_speed = values[3];
#endif
    halation_chosen();
    return 1;
}

static int halation_encode(struct x70_json_writer *w)
{
    const int values[] = {
        halation_strength, halation_color, halation_size,
#if FM_HALATION_HALF
        halation_speed == HALATION_FULL,
#endif
    };
    return FM_JsonWriteChoices(w, halation_fields, HALATION_FIELDS, values);
}

static char settings_buffer[96];
FM_NATIVE_SETTINGS_SECTION(halation_settings, WHEN_READY, "halation",
                           halation_decode, halation_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
