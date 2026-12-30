#ifndef FM_NEGATIVE_SETTINGS_H
#define FM_NEGATIVE_SETTINGS_H

#include "fm_json_choices.h"
#include "x70_json.h"
#include "x70_settings.h"

FM_NATIVE_SETTINGS_SHARED volatile int negative_enabled;

static const char *const stored_modes[2] = {"off", "on"};
static const struct FM_JsonChoice negative_fields[] = {{"negative", stored_modes, 2, 0, 0}};

static int negative_decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int enabled;
    if (x70_json_parse(&json, text, length, tokens, 3) || FM_JsonReadChoices(&json, negative_fields, 1, &enabled))
        return -22;
    negative_enabled = enabled;
    return 1;
}

static int negative_encode(struct x70_json_writer *w)
{
    const int enabled = negative_enabled;
    return FM_JsonWriteChoices(w, negative_fields, 1, &enabled);
}

static char settings_buffer[32];
FM_NATIVE_SETTINGS_SECTION(negative_settings, WHEN_READY, "film-negative",
                           negative_decode, negative_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
