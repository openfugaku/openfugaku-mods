/* Version 1 recipe documents rewritten as version 2 (upgrade.h). */
#include <string.h>
#include "upgrade.h"
#include "x70_json.h"
#include "x70_tone_text.h"
#include "../lib/tone-effects/include/x70_tone_fx.h"

enum value_kind { RAW, SWITCH, LEVEL, ISO };
enum group {
    ROOT, WHITE_BALANCE, GRAIN, SHOOTING, AUTO_ISO, HALATION, LIGHT_LEAKS, FILM_BORDERS, DATE_STAMP, MATTE, GROUPS
};
static const char *const group_names[GROUPS] = {
    0, "white_balance", "grain", "shooting", "auto_iso", "halation", "light_leaks", "film_borders", "date_stamp",
    "matte"
};
/* Every version 1 field that version 2 moved, renamed or retyped, in group
 * order; auto_iso is inside shooting. tones() converts the two text fields. */
static const struct field {
    const char *old, *name;
    unsigned char group, kind;
} fields[] = {
    {"high_iso_nr", "noise_reduction", ROOT, RAW},
    {"negative", "negative", ROOT, SWITCH},
    {"white_balance", "mode", WHITE_BALANCE, RAW},
    {"wb_kelvin", "kelvin", WHITE_BALANCE, RAW},
    {"white_balance_red", "shift_red", WHITE_BALANCE, RAW},
    {"white_balance_blue", "shift_blue", WHITE_BALANCE, RAW},
    {"grain_roughness", "roughness", GRAIN, RAW},
    {"grain_size", "size", GRAIN, RAW},
    {"iso", "iso", SHOOTING, ISO},
    {"exposure_compensation_thirds", "exposure_compensation", SHOOTING, RAW},
    {"photometry", "photometry", SHOOTING, RAW},
    {"auto_iso1", "preset_1", AUTO_ISO, RAW},
    {"auto_iso2", "preset_2", AUTO_ISO, RAW},
    {"auto_iso3", "preset_3", AUTO_ISO, RAW},
    {"halation_strength", "strength", HALATION, RAW},
    {"halation_color", "color", HALATION, RAW},
    {"halation_size", "size", HALATION, RAW},
    {"light_leaks", "level", LIGHT_LEAKS, LEVEL},
    {"light_leaks_color", "color", LIGHT_LEAKS, RAW},
    {"light_leaks_expired", "expired", LIGHT_LEAKS, SWITCH},
    {"film_borders", "enabled", FILM_BORDERS, SWITCH},
    {"film_borders_style", "style", FILM_BORDERS, RAW},
    {"date_stamp", "enabled", DATE_STAMP, SWITCH},
    {"date_stamp_style", "style", DATE_STAMP, RAW},
    {"date_stamp_format", "format", DATE_STAMP, RAW},
    {"date_stamp_corner", "corner", DATE_STAMP, RAW},
    {"matte_enabled", "enabled", MATTE, RAW},
    {"matte_color", "color", MATTE, RAW},
    {"matte_border", "border", MATTE, RAW},
    {"matte_shrink", "shrink", MATTE, SWITCH},
    {"matte_ratio", "ratio", MATTE, RAW},
};
#define FIELDS ((int)(sizeof fields / sizeof fields[0]))
static const char *const tone_fields[] = {"tone_effects", "monochromatic_color"};

static int is(const struct x70_json *d, int token, const char *text)
{
    const jsmntok_t *t = &d->tokens[token];
    return t->type != JSMN_OBJECT && FM_JsonStringEquals(d->text + t->start, t->end - t->start, text);
}
static void raw(struct x70_json_writer *w, const struct x70_json *d, int token)
{
    const jsmntok_t *t = &d->tokens[token];
    int quote = t->type == JSMN_STRING;
    x70_json_raw(w, d->text + t->start - quote, t->end - t->start + 2 * quote);
}
static void separate(struct x70_json_writer *w)
{
    if (w->length && w->out[w->length - 1] != '{') x70_json_text(w, ",");
}
static void name(struct x70_json_writer *w, const char *text)
{
    separate(w);
    x70_json_quote(w, text, 32);
    x70_json_text(w, ":");
}
static void name_text(struct x70_json_writer *w, const char *field, const char *text)
{
    name(w, field);
    x70_json_quote(w, text, 16);
}
static void name_int(struct x70_json_writer *w, const char *field, int number)
{
    name(w, field);
    x70_json_int(w, number);
}
static void open(struct x70_json_writer *w, const char *field)
{
    name(w, field);
    x70_json_text(w, "{");
}

/* The version 1 field the member at `key` is, or -1. Version 2 reuses some of
 * the names for an object, and "negative" for a boolean. */
static int old_field(const struct x70_json *d, int key)
{
    int i;
    for (i = 0; i < FIELDS; ++i) {
        if (!is(d, key, fields[i].old)) continue;
        if (fields[i].group == ROOT && fields[i].kind == SWITCH) return d->tokens[key + 1].type == JSMN_STRING ? i : -1;
        if (fields[i].group == AUTO_ISO || !strcmp(fields[i].old, "matte_ratio")) return i;
        return d->tokens[key + 1].type != JSMN_OBJECT ? i : -1;
    }
    return -1;
}
static int old_tone(const struct x70_json *d, int key)
{
    return d->tokens[key + 1].type == JSMN_STRING && (is(d, key, tone_fields[0]) || is(d, key, tone_fields[1]));
}
static int is_old(const struct x70_json *d, int object)
{
    int i, key = object + 1;
    if (d->tokens[object].type != JSMN_OBJECT) return 0;
    for (i = 0; i < d->tokens[object].size; ++i, key = x70_json_next(d, key + 1))
        if (old_field(d, key) >= 0 || old_tone(d, key) || is(d, key, "v")) return 1;
    return 0;
}

/* A value version 2 does not have is copied, and its parser refuses it. */
static void value(struct x70_json_writer *w, const struct x70_json *d, int token, int kind)
{
    int iso;
    if (kind == SWITCH && is(d, token, "on")) x70_json_text(w, "true");
    else if (kind == SWITCH && is(d, token, "off")) x70_json_text(w, "false");
    else if (kind == LEVEL && is(d, token, "subtle")) x70_json_text(w, "\"low\"");
    else if (kind == LEVEL && is(d, token, "strong")) x70_json_text(w, "\"high\"");
    else if (kind == ISO && !x70_json_integer(d, token, &iso)) {
        x70_json_text(w, iso < 0 ? "\"auto_" : "\"");
        x70_json_int(w, iso < 0 ? -iso : iso);
        x70_json_text(w, "\"");
    } else raw(w, d, token);
}
/* Older saves wrote ISO 0 when the live ISO was unavailable; 64 and 80 are
 * extended values version 2 does not have. */
static int no_iso(const struct x70_json *d, int token)
{
    int iso;
    return !x70_json_integer(d, token, &iso) && (iso == 0 || iso == 64 || iso == 80);
}
static void close_group(struct x70_json_writer *w, int group)
{
    if (group) x70_json_text(w, group == AUTO_ISO ? "}}" : "}");
}
static void moved_fields(struct x70_json_writer *w, const struct x70_json *d, int object)
{
    int i, group = ROOT;
    for (i = 0; i < FIELDS; ++i) {
        const struct field *f = &fields[i];
        int token = x70_json_find(d, object, f->old);
        if (token < 0 || old_field(d, token - 1) != i || (f->kind == ISO && no_iso(d, token))) continue;
        if (f->group != group) {
            if (!(group == SHOOTING && f->group == AUTO_ISO)) {
                close_group(w, group);
                if (f->group == AUTO_ISO) open(w, group_names[SHOOTING]);
            }
            open(w, group_names[f->group]);
            group = f->group;
        }
        name(w, f->name);
        value(w, d, token, f->kind);
    }
    close_group(w, group);
}

#define NOT_NAMED (-100)
/* The vignette counts MEDIUM; the other tones have no such step. */
static const char *const vignettes[] = {"off", "weak", "medium", "strong"};
static const char *const strengths[] = {"off", "weak", "strong"};
static const char *const hues[X70_TONE_HUES] = {
    "red", "orange", "yellow", "green", "cyan", "blue", "violet", "magenta"
};
static int tones(struct x70_json_writer *w, const struct x70_json *d, int object)
{
    struct x70_tone_settings t = {
        NOT_NAMED, NOT_NAMED, NOT_NAMED, NOT_NAMED, NOT_NAMED, NOT_NAMED, NOT_NAMED, NOT_NAMED, NOT_NAMED
    };
    char text[97];
    int i;
    for (i = 0; i < 2; ++i) {
        int token = x70_json_find(d, object, tone_fields[i]);
        if (token < 0 || !old_tone(d, token - 1)) continue;
        if (x70_json_string(d, token, text, sizeof text) < 0 || !x70_tone_text_parse(text, &t)) return -22;
    }
    if (t.vignette != NOT_NAMED) name_text(w, "vignette", vignettes[t.vignette]);
    if (t.rolloff != NOT_NAMED) name_text(w, "highlight_rolloff", strengths[t.rolloff]);
    if (t.wc != NOT_NAMED || t.mg != NOT_NAMED) {
        open(w, "monochromatic_color");
        if (t.wc != NOT_NAMED) name_int(w, "warm_cool", t.wc);
        if (t.mg != NOT_NAMED) name_int(w, "magenta_green", t.mg);
        x70_json_text(w, "}");
    }
    if (t.shadow != NOT_NAMED || t.highlight != NOT_NAMED || t.balance != NOT_NAMED) {
        open(w, "split_toning");
        if (t.shadow_hue != NOT_NAMED) name_text(w, "shadows_color", hues[t.shadow_hue]);
        if (t.shadow != NOT_NAMED) name_text(w, "shadows_strength", strengths[t.shadow]);
        if (t.highlight_hue != NOT_NAMED) name_text(w, "highlights_color", hues[t.highlight_hue]);
        if (t.highlight != NOT_NAMED) name_text(w, "highlights_strength", strengths[t.highlight]);
        if (t.balance != NOT_NAMED) name_int(w, "balance", t.balance);
        x70_json_text(w, "}");
    }
    return 0;
}

/* The object's members: those version 2 kept as they are, then the moved ones. */
static int members(struct x70_json_writer *w, const struct x70_json *d, int object, int root)
{
    int i, key = object + 1;
    for (i = 0; i < d->tokens[object].size; ++i, key = x70_json_next(d, key + 1)) {
        if (old_field(d, key) >= 0 || old_tone(d, key) || (root && is(d, key, "v"))) continue;
        separate(w);
        raw(w, d, key);
        x70_json_text(w, ":");
        if (root && is(d, key, "overrides") && d->tokens[key + 1].type == JSMN_OBJECT) {
            int n, processor = key + 2;
            x70_json_text(w, "{");
            for (n = 0; n < d->tokens[key + 1].size; ++n, processor = x70_json_next(d, processor + 1)) {
                separate(w);
                raw(w, d, processor);
                x70_json_text(w, ":");
                if (d->tokens[processor + 1].type != JSMN_OBJECT) return -22;
                x70_json_text(w, "{");
                if (members(w, d, processor + 1, 0) < 0) return -22;
                x70_json_text(w, "}");
            }
            x70_json_text(w, "}");
        } else raw(w, d, key + 1);
    }
    moved_fields(w, d, object);
    return tones(w, d, object);
}
static int upgrade(const struct x70_json *d, struct x70_json_writer *w)
{
    int i, overrides = x70_json_find(d, 0, "overrides"), old = is_old(d, 0);
    if (overrides >= 0 && d->tokens[overrides].type == JSMN_OBJECT) {
        int processor = overrides + 1;
        for (i = 0; i < d->tokens[overrides].size; ++i, processor = x70_json_next(d, processor + 1))
            old |= is_old(d, processor + 1);
    }
    if (!old) return 0;
    x70_json_text(w, "{");
    if (x70_json_find(d, 0, "schema_version") < 0) name_int(w, "schema_version", 2);
    if (members(w, d, 0, 1) < 0) return -22;
    x70_json_text(w, "}");
    return 1;
}
int FM_RecipeUpgrade(const char *text, int length, char *out, int capacity)
{
    if (!text || length <= 0 || !out || capacity <= 0) return -22;
    return x70_json_rewrite(text, length, upgrade, out, capacity);
}
