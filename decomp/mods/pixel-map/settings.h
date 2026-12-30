#ifndef FM_PIXEL_MAP_SETTINGS_H
#define FM_PIXEL_MAP_SETTINGS_H

#include "fm_json_choices.h"
#include "x70_json.h"
#include "x70_settings.h"

FM_NATIVE_SETTINGS_SHARED volatile int pixel_map_enabled;

/* The row was loaded, from any task. */
static void loaded(void);

/* {"enabled": "on"}, or {} for OFF. */
static const char *const stored_modes[2] = {"off", "on"};
static const struct FM_JsonChoice pixel_map_fields[] = {{"enabled", stored_modes, 2, 0, 0}};

static int settings_decode(const char *text, int length)
{
    jsmntok_t tokens[4];
    struct x70_json json;
    int enabled;
    if (x70_json_parse(&json, text, length, tokens, 4) || FM_JsonReadChoices(&json, pixel_map_fields, 1, &enabled))
        return -22;
    pixel_map_enabled = enabled;
    loaded();
    return 1;
}

static int settings_encode(struct x70_json_writer *w)
{
    const int enabled = pixel_map_enabled != 0;
    return FM_JsonWriteChoices(w, pixel_map_fields, 1, &enabled);
}

static char settings_buffer[32];
FM_NATIVE_SETTINGS_SECTION(pixel_map_settings, WHEN_READY, "pixel_map",
                           settings_decode, settings_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
