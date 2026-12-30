#ifndef FM_COLOR_CHROME_SETTINGS_H
#define FM_COLOR_CHROME_SETTINGS_H

#include "fm_still_color.h"
#include "fm_json_choices.h"
#include "x70_color_chrome_setting.h"
#include "x70_json.h"
#include "x70_settings.h"

/* The user's levels, as lib/color-chrome numbers them. Where the camera has
 * COLOR CHROME EFFECT of its own, EFFECT stays OFF and is not saved. */
FM_NATIVE_SETTINGS_SHARED volatile int color_chrome_effect, color_chrome_blue;

static const char *const stored_levels[X70_CHROME_LEVELS] = {"off", "weak", "strong"};
static const struct FM_JsonChoice chrome_fields[] = {
#if !FM_STILL_COLOR_STOCK_EFFECT
    {"effect", stored_levels, X70_CHROME_LEVELS, X70_CHROME_OFF, NULL},
#endif
    {"blue", stored_levels, X70_CHROME_LEVELS, X70_CHROME_OFF, NULL},
};
enum { CHROME_FIELDS = sizeof chrome_fields / sizeof chrome_fields[0], CHROME_TOKENS = 1 + 2 * CHROME_FIELDS };

/* After every change of the levels, from any task. */
static void chrome_chosen(void);

static int chrome_decode(const char *text, int length)
{
    jsmntok_t tokens[CHROME_TOKENS];
    struct x70_json json;
    int values[CHROME_FIELDS];
    if (x70_json_parse(&json, text, length, tokens, CHROME_TOKENS) ||
        FM_JsonReadChoices(&json, chrome_fields, CHROME_FIELDS, values))
        return -22;
#if !FM_STILL_COLOR_STOCK_EFFECT
    color_chrome_effect = values[0];
#endif
    color_chrome_blue = values[CHROME_FIELDS - 1];
    chrome_chosen();
    return 1;
}

static int chrome_encode(struct x70_json_writer *w)
{
    const int values[] = {
#if !FM_STILL_COLOR_STOCK_EFFECT
        color_chrome_effect,
#endif
        color_chrome_blue,
    };
    return FM_JsonWriteChoices(w, chrome_fields, CHROME_FIELDS, values);
}

static char settings_buffer[64];
FM_NATIVE_SETTINGS_SECTION(color_chrome_settings, WHEN_READY, "color-chrome",
                           chrome_decode, chrome_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
