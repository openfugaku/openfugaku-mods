/* Persistent zone readout preferences (SETTINGS.JSN [zone_focus]):
 * {"enabled": "on"|"off", "in_af": "on"|"off", "coc": "standard"|"strict",
 * "units": "meters"|"feet"}; defaults are omitted. */
#include "zone.h"
#include "fm_json.h"
#include "x70_json.h"

volatile int zone_enabled, zone_in_af, zone_coc, zone_feet;

static char settings_buffer[96];

static int boolean(const struct x70_json *json, const char *name, int *out)
{
    int token = x70_json_find(json, 0, name);
    char value[8];

    if (token < 0)
        return 0;
    if (x70_json_string(json, token, value, sizeof value) < 0)
        return -22;
    if (!__builtin_strcmp(value, "on"))
        *out = 1;
    else if (!__builtin_strcmp(value, "off"))
        *out = 0;
    else
        return -22;
    return 1;
}

static int choice(const struct x70_json *json, const char *name, const char *first, const char *second, int *out)
{
    int token = x70_json_find(json, 0, name);
    char value[12];

    if (token < 0)
        return 0;
    if (x70_json_string(json, token, value, sizeof value) < 0)
        return -22;
    if (!__builtin_strcmp(value, second))
        *out = 1;
    else if (!__builtin_strcmp(value, first))
        *out = 0;
    else
        return -22;
    return 1;
}

static int settings_decode(const char *text, int length)
{
    jsmntok_t tokens[10];
    struct x70_json json;
    int enabled = 0, in_af = 0, coc = 0, feet = 0, a, b, c, d;

    if (x70_json_parse(&json, text, length, tokens, 10) || tokens[0].type != JSMN_OBJECT)
        return -22;
    a = boolean(&json, "enabled", &enabled);
    b = boolean(&json, "in_af", &in_af);
    c = choice(&json, "coc", "standard", "strict", &coc);
    d = choice(&json, "units", "meters", "feet", &feet);
    if (a < 0 || b < 0 || c < 0 || d < 0 || a + b + c + d != tokens[0].size)
        return -22;
    zone_enabled = enabled;
    zone_in_af = in_af;
    zone_coc = coc;
    zone_feet = feet;
    zone_changed();
    return 1;
}

static void put(struct x70_json_writer *w, int *first, const char *name, const char *value)
{
    if (!*first)
        x70_json_text(w, ",");
    x70_json_text(w, "\"");
    x70_json_text(w, name);
    x70_json_text(w, "\":\"");
    x70_json_text(w, value);
    x70_json_text(w, "\"");
    *first = 0;
}

static int settings_encode(struct x70_json_writer *w)
{
    int first = 1;

    x70_json_text(w, "{");
    if (zone_enabled)
        put(w, &first, "enabled", "on");
    if (zone_in_af)
        put(w, &first, "in_af", "on");
    if (zone_coc)
        put(w, &first, "coc", "strict");
    if (zone_feet)
        put(w, &first, "units", "feet");
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}

FM_NATIVE_SETTINGS_SECTION(zone_settings, WHEN_READY, "zone_focus",
                           settings_decode, settings_encode, settings_buffer, sizeof settings_buffer, 0);
