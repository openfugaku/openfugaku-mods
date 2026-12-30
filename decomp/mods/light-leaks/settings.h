#ifndef FM_LIGHT_LEAKS_SETTINGS_H
#define FM_LIGHT_LEAKS_SETTINGS_H

#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json_choices.h"
#include "film_effects.h"
#include "x70_light_leaks.h"

/* The user's choices: a level (x70_leak_level), a color (x70_leak_color),
 * EXPIRED, and RANDOM, which only a kernel with the random model reads. */
FM_NATIVE_SETTINGS_SHARED volatile int light_leaks_level =
    FM_LEAK_LOOK ? X70_LEAK_SUBTLE + (FM_LEAK_LOOK - 1) / X70_LEAK_COLORS : X70_LEAK_OFF;
FM_NATIVE_SETTINGS_SHARED volatile int light_leaks_color = FM_LEAK_LOOK ? (FM_LEAK_LOOK - 1) % X70_LEAK_COLORS : 0;
FM_NATIVE_SETTINGS_SHARED volatile int light_leaks_expired;
FM_NATIVE_SETTINGS_SHARED volatile int light_leaks_random = 1;

#if FM_FILM_EFFECTS_ONE_ROW
/* One row chooses a level and a color together, saved as {"value": 0..6}. */
enum { ONE_ROW_CHOICES = 1 + (X70_LEAK_LEVELS - 1) * X70_LEAK_COLORS };
#define LIGHT_LEAKS_SECTION "light_leaks"

static int one_row_value(void)
{
    int level = light_leaks_level;
    return level == X70_LEAK_OFF ? 0 : 1 + (level - X70_LEAK_SUBTLE) * X70_LEAK_COLORS + light_leaks_color;
}

static int choose_one_row(int value)
{
    if (value < 0 || value >= ONE_ROW_CHOICES)
        return 0;
    light_leaks_level = value ? X70_LEAK_SUBTLE + (value - 1) / X70_LEAK_COLORS : X70_LEAK_OFF;
    light_leaks_color = value ? (value - 1) % X70_LEAK_COLORS : X70_LEAK_WARM;
    return 1;
}

static int light_leaks_decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int value;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT || tokens[0].size != 1 ||
        x70_json_integer(&json, x70_json_find(&json, 0, "value"), &value) || !choose_one_row(value))
        return -22;
    return 1;
}

static int light_leaks_encode(struct x70_json_writer *w)
{
    x70_json_text(w, "{\"value\":");
    x70_json_int(w, one_row_value());
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
#else
#define LIGHT_LEAKS_SECTION "light-leaks"

/* In x70_leak_level's order. Either spelling loads on every body. */
static const char *const stored_levels[] = {"off", "subtle", "strong", "mid"};
static const char *const other_levels[] = {"off", "low", "high", "mid"};
static const char *const stored_colors[X70_LEAK_COLORS] = {"warm", "red", "rainbow"};
static const char *const stored_switch[2] = {"off", "on"};

static const struct FM_JsonChoice light_leaks_fields[] = {
    {"leaks", stored_levels, X70_LEAK_LEVELS, X70_LEAK_OFF, other_levels},
    {"color", stored_colors, X70_LEAK_COLORS, X70_LEAK_WARM, 0},
    {"expired", stored_switch, 2, 0, 0},
    {"random", stored_switch, 2, 1, 0},
};
enum { LEAK_FIELDS = sizeof light_leaks_fields / sizeof light_leaks_fields[0], LEAK_TOKENS = 1 + 2 * LEAK_FIELDS };

static int light_leaks_decode(const char *text, int length)
{
    jsmntok_t tokens[LEAK_TOKENS];
    struct x70_json json;
    int values[LEAK_FIELDS];
    if (x70_json_parse(&json, text, length, tokens, LEAK_TOKENS) ||
        FM_JsonReadChoices(&json, light_leaks_fields, LEAK_FIELDS, values))
        return -22;
    light_leaks_level = values[0];
    light_leaks_color = values[1];
    light_leaks_expired = values[2];
    light_leaks_random = values[3];
    return 1;
}

static int light_leaks_encode(struct x70_json_writer *w)
{
    const int values[] = {light_leaks_level, light_leaks_color, light_leaks_expired, light_leaks_random};
    return FM_JsonWriteChoices(w, light_leaks_fields, LEAK_FIELDS, values);
}
#endif

static char settings_buffer[96];
FM_NATIVE_SETTINGS_SECTION(light_leaks_settings, WHEN_READY, LIGHT_LEAKS_SECTION,
                           light_leaks_decode, light_leaks_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
