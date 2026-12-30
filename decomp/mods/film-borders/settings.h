#ifndef FM_FILM_BORDERS_SETTINGS_H
#define FM_FILM_BORDERS_SETTINGS_H

#include <string.h>
#include "film_effects.h"
#include "fm_film_border.h"
#include "x70_json.h"
#include "x70_settings.h"

/* BORDERS 0 OFF or 1 ON, STYLE an FM_Border_style, kept while BORDERS is
 * OFF, and the next frame of the roll, 1..36 (0 before the first). */
FM_NATIVE_SETTINGS_SHARED volatile int borders_enabled = FM_BORDER_STYLE != 0;
FM_NATIVE_SETTINGS_SHARED volatile int borders_style = FM_BORDER_STYLE ? FM_BORDER_STYLE - 1 : FM_BORDER_NEGATIVE;
FM_NATIVE_SETTINGS_SHARED volatile int borders_frame;

/* After every change of the choices, from any task. */
static void borders_chosen(void);

static int borders_valid(int enabled, int style)
{
    return (enabled == 0 || enabled == 1) && style >= 0 && style < FM_BORDER_STYLES;
}

/* BORDERS and STYLE as one choice: 0 OFF, else a style and one. */
static int one_choice(void)
{
    return borders_enabled == 1 && borders_valid(1, borders_style) ? borders_style + 1 : 0;
}

#if FM_FILM_EFFECTS_ONE_ROW
/* One row chooses both, saved as {"value": 0..5}. */
#define BORDERS_SECTION "film_borders"

static int choose_one(int value)
{
    if (value < 0 || value > FM_BORDER_STYLES)
        return 0;
    if (value)
        borders_style = value - 1;
    borders_enabled = value != 0;
    borders_chosen();
    return 1;
}

static int borders_decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int value;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT || tokens[0].size != 1 ||
        x70_json_integer(&json, x70_json_find(&json, 0, "value"), &value) || !choose_one(value))
        return -22;
    return 1;
}

static int borders_encode(struct x70_json_writer *w)
{
    x70_json_text(w, "{\"value\":");
    x70_json_int(w, one_choice());
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
#else
/* {"borders": off | on, "style": ..., "frame": 1..36}, defaults omitted. */
#define BORDERS_SECTION "film-borders"

static const char *const stored_modes[2] = {"off", "on"};
static const char *const stored_styles[FM_BORDER_STYLES] = {"negative", "slide", "instant", "thin", "conversion"};

/* 0 absent, 1 found (*out set), -22 not one of the names. */
static int member(const struct x70_json *json, const char *key, const char *const *names, int count, int *out)
{
    char value[12];
    int token = x70_json_find(json, 0, key), i;
    if (token < 0)
        return 0;
    if (x70_json_string(json, token, value, sizeof value) < 0)
        return -22;
    for (i = 0; i < count; ++i)
        if (!strcmp(value, names[i])) {
            *out = i;
            return 1;
        }
    return -22;
}

/* The whole section is checked before any choice changes under a shot. */
static int borders_decode(const char *text, int length)
{
    jsmntok_t tokens[7];
    struct x70_json json;
    int enabled = 0, style = FM_BORDER_NEGATIVE, frame = 0, modes, styles, token;
    if (x70_json_parse(&json, text, length, tokens, 7) || tokens[0].type != JSMN_OBJECT)
        return -22;
    modes = member(&json, "borders", stored_modes, 2, &enabled);
    styles = member(&json, "style", stored_styles, FM_BORDER_STYLES, &style);
    token = x70_json_find(&json, 0, "frame");
    if (token >= 0 && (x70_json_integer(&json, token, &frame) || frame < 1 || frame > 36))
        return -22;
    if (modes < 0 || styles < 0 || modes + styles + (token >= 0) != tokens[0].size)
        return -22;
    borders_enabled = enabled;
    borders_style = style;
    borders_frame = frame;
    borders_chosen();
    return 1;
}

static int borders_encode(struct x70_json_writer *w)
{
    const int enabled = borders_enabled, style = borders_style, frame = borders_frame;
    const char *separator = "";
    if (!borders_valid(enabled, style) || frame < 0 || frame > 36)
        return -1;
    x70_json_text(w, "{");
    if (enabled) {
        x70_json_text(w, "\"borders\":\"on\"");
        separator = ",";
    }
    if (style != FM_BORDER_NEGATIVE) {
        x70_json_text(w, separator);
        x70_json_text(w, "\"style\":\"");
        x70_json_text(w, stored_styles[style]);
        x70_json_text(w, "\"");
        separator = ",";
    }
    if (frame) {
        x70_json_text(w, separator);
        x70_json_text(w, "\"frame\":");
        x70_json_int(w, frame);
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
#endif

static char settings_buffer[96];
FM_NATIVE_SETTINGS_SECTION(borders_settings, WHEN_READY, BORDERS_SECTION,
                           borders_decode, borders_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
