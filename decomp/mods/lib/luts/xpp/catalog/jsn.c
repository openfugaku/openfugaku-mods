/* A prepared LUT's film document: the four catalog fields (name, short,
 * description, input), the prepared mode and its still and live curves. The
 * catalog checks them itself (the film schema codec is not a public header);
 * the engine's own parser is the authority for the recipe. Host-testable: no
 * card or firmware call. */
#include <string.h>
#include "fm_json.h"
#include "internal.h"

/* The film schema's top-level members, catalog-only ones first. The catalog
 * fields are removed from the scan's buffer before the rest is checked. */
enum {
    FIELD_NAME, FIELD_SHORT, FIELD_DESCRIPTION, FIELD_INPUT,
    MEMBER_AUTHOR, MEMBER_ICON, MEMBER_BASE, MEMBER_TOOL_SOURCES,
    MEMBER_MATRIX, MEMBER_MODE, MEMBER_LIVE, MEMBER_PREVIEW,
    MEMBER_CHROMA, MEMBER_LUMA, MEMBER_TONE_CURVE, MEMBER_POSITION,
    MEMBER_OVERRIDES, MEMBER_COUNT
};
enum { FIELD_COUNT = FIELD_INPUT + 1 };

static const char *const member_names[MEMBER_COUNT] = {
    "name", "short", "description", "input", "author", "icon", "base",
    "tool_sources", "matrix", "mode", "live", "preview", "chroma", "luma",
    "tone_curve", "position", "overrides",
};

struct member {
    int start, end, value_start, field;
};

/* One JSON value's bytes: [start, end). */
struct value {
    int start, end;
};

/* The engine's native tone geometry: nine width exponents and 28 u14 points
 * per channel (lib/film-storage's parser). */
static const unsigned char still_widths[9] = {2, 2, 3, 4, 5, 5, 5, 6, 6};

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Index just past the string that starts at `start` (a quote); -1 on a bad one. */
static int string_end(const char *text, int length, int start)
{
    int i;
    for (i = start + 1; i < length; ++i) {
        if (text[i] == '\\') {
            if (++i >= length)
                return -1;
            continue;
        }
        if (text[i] == '"')
            return i + 1;
        if ((unsigned char)text[i] < 32)
            return -1;
    }
    return -1;
}

/* Index just past the value that starts at `start`. */
static int value_end(const char *text, int length, int start)
{
    int depth = 0, i;
    if (start >= length)
        return -1;
    if (text[start] == '"')
        return string_end(text, length, start);
    for (i = start; i < length; ++i) {
        char c = text[i];
        if (c == '"') {
            int end = string_end(text, length, i);
            if (end < 0)
                return -1;
            i = end - 1;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            if (!depth)
                return i;
            --depth;
        } else if (c == ',' && !depth) {
            return i;
        }
    }
    return depth ? -1 : length;
}

/* ---- nested values of a prepared document ---- */

static int skip_space(const char *text, int length, int i)
{
    while (i < length && is_space(text[i]))
        ++i;
    return i;
}

/* Reads one object value's members: every name must be in `names` exactly
 * once. `values[i]` receives member i's value span. Returns 1 when the object
 * has no unknown or duplicate member, else 0. The document is already
 * balanced; this only checks the members one level deep. */
static int object_members(const char *text, int length, const struct value *object,
                          const char *const *names, int count, struct value *values,
                          unsigned int *seen)
{
    int i;
    *seen = 0;
    if (object->start >= length || text[object->start] != '{')
        return 0;
    for (i = skip_space(text, length, object->start + 1);
         i < object->end && text[i] != '}';) {
        int key_end, colon, start, end, member;
        if (text[i] != '"')
            return 0;
        end = string_end(text, length, i);
        if (end < 0 || end > object->end)
            return 0;
        key_end = end - 1;
        colon = skip_space(text, length, end);
        if (colon >= object->end || text[colon] != ':')
            return 0;
        start = skip_space(text, length, colon + 1);
        end = value_end(text, length, start);
        if (start >= object->end || end < 0 || end > object->end)
            return 0;
        for (member = 0; member < count; ++member)
            if (FM_JsonStringEquals(text + i + 1, key_end - i - 1, names[member]))
                break;
        if (member == count || (*seen & (1u << member)))
            return 0;
        *seen |= 1u << member;
        values[member].start = start;
        values[member].end = end;
        i = skip_space(text, length, end);
        if (i < object->end && text[i] == ',')
            i = skip_space(text, length, i + 1);
        else if (i < object->end && text[i] != '}')
            return 0;           /* a member must be followed by , or } */
        else
            break;
    }
    return 1;
}

/* Counts the integers of an array value, each within [low, high]; `out`
 * receives them up to `capacity` (a longer array is malformed, as the engine
 * refuses it). Returns the count, or -1 for a bad value. */
static int array_integers(const char *text, int length, const struct value *array,
                          int low, int high, int *out, int capacity)
{
    int i = array->start, count = 0;
    if (i >= array->end || text[i] != '[')
        return -1;
    i = skip_space(text, length, i + 1);
    if (i < array->end && text[i] == ']')
        return 0;
    for (;;) {
        int negative = 0, value = 0, digits = 0;
        if (count >= capacity || i >= array->end)
            return -1;
        if (text[i] == '-') {
            negative = 1;
            ++i;
        }
        while (i < array->end && text[i] >= '0' && text[i] <= '9') {
            if (value > 999999)
                return -1;
            value = value * 10 + (text[i] - '0');
            ++i;
            ++digits;
        }
        if (!digits)
            return -1;
        value = negative ? -value : value;
        if (value < low || value > high)
            return -1;
        if (out)
            out[count] = value;
        ++count;
        i = skip_space(text, length, i);
        if (i >= array->end)
            return -1;
        if (text[i] == ']')
            break;
        if (text[i] != ',')
            return -1;
        i = skip_space(text, length, i + 1);
    }
    return count;
}

/* One channel curve of a still recipe: widths and points, table optional.
 * `present` is set when either array is non-empty; a present curve must be
 * the engine's native shape. */
static int still_curve(const char *text, int length, const struct value *curve, int *present)
{
    static const char *const names[] = {"widths", "points", "table"};
    struct value values[3];
    unsigned int seen;
    int widths[9], points[28], width_count, point_count, i;
    *present = 0;
    if (!object_members(text, length, curve, names, 3, values, &seen))
        return 0;
    if ((seen & 4u) && (values[2].start >= length || text[values[2].start] != '"'))
        return 0;
    width_count = (seen & 1u) ? array_integers(text, length, &values[0], 0, 8, widths, 9) : 0;
    point_count = (seen & 2u) ? array_integers(text, length, &values[1], 0, 16383, points, 28) : 0;
    if (width_count < 0 || point_count < 0)
        return 0;
    if (!width_count && !point_count)
        return 1;
    *present = 1;
    if (width_count != 9 || point_count != 28)
        return 0;
    for (i = 0; i < 9; ++i)
        if (widths[i] != still_widths[i])
            return 0;
    for (i = 1; i < 28; ++i)
        if (points[i] < points[i - 1])
            return 0;
    return 1;
}

/* The still recipe's "tone_curve": the three channel curves. With `require`
 * (still-n) they must all be present and valid; otherwise only a non-empty
 * channel array is checked, the way the engine uses them for hardware V2.
 * `channels` is set when the document carries such a curve. */
static int tone_curve_check(const char *text, int length, const struct value *tone, int require,
                            int *channels)
{
    static const char *const names[] = {"combined", "red", "green", "blue"};
    struct value curves[4];
    unsigned int seen;
    int i;
    *channels = 0;
    if (!object_members(text, length, tone, names, 4, curves, &seen))
        return 0;
    for (i = 1; i < 4; ++i) {
        int present;
        if (!(seen & (1u << i)))
            continue;
        if (!still_curve(text, length, &curves[i], &present))
            return 0;
        *channels |= present;
    }
    if (!require && !*channels)
        return 1;
    for (i = 1; i < 4; ++i) {
        int present;
        if (!(seen & (1u << i)) || !still_curve(text, length, &curves[i], &present) || !present)
            return 0;
    }
    *channels = 1;
    return 1;
}

/* The independent optional "live" fit: one Q10 matrix and 28 u14 points per
 * channel, all four members or none (the engine's parser). */
static int live_recipe(const char *text, int length, const struct value *live)
{
    static const char *const names[] = {"matrix", "red", "green", "blue"};
    struct value values[4];
    unsigned int seen;
    int points[28], i;
    if (!object_members(text, length, live, names, 4, values, &seen))
        return 0;
    if (!seen)
        return 1;
    if (seen != 15u)
        return 0;
    if (array_integers(text, length, &values[0], -4096, 4095, points, 9) != 9)
        return 0;
    for (i = 1; i < 4; ++i)
        if (array_integers(text, length, &values[i], 0, 16383, points, 28) != 28)
            return 0;
    return 1;
}

/* The "mode" member's name, exactly as the film schema's enum spells it. */
static int mode_from_text(const char *text, const struct value *mode)
{
    int length = mode->end - mode->start - 2;
    const char *name = text + mode->start + 1;
    if (length < 0)
        return LUT_MODE_UNKNOWN;
    if (FM_JsonStringEquals(name, length, "residual"))
        return LUT_MODE_RESIDUAL;
    if (FM_JsonStringEquals(name, length, "still-n"))
        return LUT_MODE_STILL_N;
    if (FM_JsonStringEquals(name, length, "hardware"))
        return LUT_MODE_HARDWARE;
    return LUT_MODE_UNKNOWN;
}

static int matrix_check(const char *text, int length, const struct value *matrix)
{
    int values[9];
    return array_integers(text, length, matrix, -4096, 4095, values, 9) == 9;
}

/* A film document's top-level member: our four catalog fields, then the film
 * schema's own. Returns the member's index in member_names[], or -1 for a
 * member the film schema does not have. */
static int member_of(const char *key, int length)
{
    int i;
    for (i = 0; i < MEMBER_COUNT; ++i)
        if ((int)strlen(member_names[i]) == length && FM_JsonStringEquals(key, length, member_names[i]))
            return i;
    return -1;
}

/* 1 for a film schema member whose value must be a string. */
static int member_is_string(int field)
{
    switch (field) {
    case FIELD_NAME: case FIELD_SHORT: case FIELD_INPUT: case MEMBER_AUTHOR:
    case MEMBER_ICON: case MEMBER_BASE: case MEMBER_MODE: case MEMBER_POSITION:
        return 1;
    default:
        return 0;
    }
}

/* One printable line: control characters become one space, non-ASCII '?'. */
static void text_field(char *out, int capacity, const char *value, int length)
{
    int i, n = 0;
    if (capacity <= 0)
        return;
    for (i = 0; i < length && n + 1 < capacity; ++i) {
        unsigned char c = (unsigned char)value[i];
        if (c < 32) {
            if (n && out[n - 1] != ' ')
                out[n++] = ' ';
        } else if (c >= 128) {
            out[n++] = '?';
        } else {
            out[n++] = (char)c;
        }
    }
    while (n > 0 && out[n - 1] == ' ')
        --n;
    out[n] = 0;
}

/* Decode the string body at [start, end) into `out`, truncated to it. A
 * value longer than the catalog's field (a description up to the film
 * schema's 511 bytes) is cut, never a reason to reject the document. */
static int string_value(char *out, int capacity, const char *text, int start, int end)
{
    char decoded[128];
    int length = FM_JsonDecodeString(text + start + 1, end - start - 2, decoded, sizeof decoded);
    if (length < 0)
        return -1;
    text_field(out, capacity, decoded, length);
    return 0;
}

int FM_LutJsn_read(char *text, int length, struct FM_LutJsn *jsn)
{
    struct member members[FIELD_COUNT];
    struct value mode, matrix, tone, live;
    unsigned int seen_mask = 0;
    int found = 0, has_mode = 0, has_matrix = 0, has_tone = 0, has_live = 0;
    int depth = 0, i = 0, k;
    memset(jsn, 0, sizeof *jsn);
    jsn->input = LUT_INPUT_UNKNOWN;
    memset(&mode, 0, sizeof mode);
    memset(&matrix, 0, sizeof matrix);
    memset(&tone, 0, sizeof tone);
    memset(&live, 0, sizeof live);
    while (i < length) {
        char c = text[i];
        if (c == '"') {
            int end = string_end(text, length, i), colon, value, finish, field;
            if (end < 0)
                return -1;
            colon = end;
            while (colon < length && is_space(text[colon]))
                ++colon;
            if (depth == 1 && colon < length && text[colon] == ':') {
                value = colon + 1;
                while (value < length && is_space(text[value]))
                    ++value;
                finish = value_end(text, length, value);
                if (finish < 0)
                    return -1;
                field = member_of(text + i + 1, end - i - 2);
                if (field < 0)
                    return -1;          /* not a film document member */
                if (seen_mask & (1u << field))
                    return -1;          /* duplicate member */
                seen_mask |= 1u << field;
                if (member_is_string(field) && text[value] != '"')
                    return -1;
                if (field < FIELD_COUNT) {
                    if (found >= FIELD_COUNT)
                        return -1;
                    members[found].start = i;
                    members[found].end = finish;
                    members[found].value_start = value;
                    members[found].field = field;
                    ++found;
                } else if (field == MEMBER_MODE) {
                    mode.start = value;
                    mode.end = finish;
                    has_mode = 1;
                } else if (field == MEMBER_MATRIX) {
                    matrix.start = value;
                    matrix.end = finish;
                    has_matrix = 1;
                } else if (field == MEMBER_TONE_CURVE) {
                    tone.start = value;
                    tone.end = finish;
                    has_tone = 1;
                } else if (field == MEMBER_LIVE) {
                    live.start = value;
                    live.end = finish;
                    has_live = 1;
                }
                i = finish;
                continue;
            }
            i = end;
            continue;
        }
        if (c == '{' || c == '[')
            ++depth;
        else if (c == '}' || c == ']')
            --depth;
        if (depth < 0)
            return -1;
        ++i;
    }
    if (depth)
        return -1;
    for (k = 0; k < found; ++k) {
        const struct member *m = &members[k];
        if (text[m->value_start] != '"')
            return -1;
        switch (m->field) {
        case FIELD_NAME:
            if (string_value(jsn->name, sizeof jsn->name, text, m->value_start, m->end))
                return -1;
            jsn->has_name = jsn->name[0] != 0;
            break;
        case FIELD_SHORT:
            if (string_value(jsn->short_name, sizeof jsn->short_name, text, m->value_start, m->end))
                return -1;
            jsn->has_short = jsn->short_name[0] != 0;
            break;
        case FIELD_DESCRIPTION:
            if (string_value(jsn->description, sizeof jsn->description, text, m->value_start, m->end))
                return -1;
            jsn->has_description = jsn->description[0] != 0;
            break;
        default: {
            char value[16];
            int input;
            if (string_value(value, sizeof value, text, m->value_start, m->end))
                return -1;
            input = FM_Lut_input_from_text(value);
            if (input > 0) {
                jsn->input = (unsigned char)input;
                jsn->has_input = 1;
            }
            break;
        }
        }
    }
    /* The prepared mode (absent: residual) and its still and live payloads.
     * The engine's parser is the authority; these are its limits. */
    if (has_mode) {
        int name = mode_from_text(text, &mode);
        if (name == LUT_MODE_UNKNOWN) {
            jsn->mode = LUT_MODE_UNKNOWN;
            return -1;                  /* not a mode the engine knows */
        }
        jsn->mode = (unsigned char)name;
    }
    if (has_live && !live_recipe(text, length, &live))
        return -1;
    if (jsn->mode == LUT_MODE_STILL_N || jsn->mode == LUT_MODE_HARDWARE) {
        int still = jsn->mode == LUT_MODE_STILL_N;
        int channels = still;           /* still-n always needs the three curves */
        if (!has_tone) {
            if (still)
                return -1;
        } else if (!tone_curve_check(text, length, &tone, still, &channels)) {
            return -1;
        }
        if (channels && (!has_matrix || !matrix_check(text, length, &matrix)))
            return -1;
    }
    /* The film schema has no "short" or "input": remove those members, highest
     * offset first, taking the separating comma with them. */
    for (k = found - 1; k >= 0; --k) {
        int start = members[k].start, end = members[k].end, after, before;
        if (members[k].field != FIELD_SHORT && members[k].field != FIELD_INPUT)
            continue;
        after = end;
        while (after < length && is_space(text[after]))
            ++after;
        if (after < length && text[after] == ',') {
            end = after + 1;
        } else {
            before = start;
            while (before > 0 && is_space(text[before - 1]))
                --before;
            if (before > 0 && text[before - 1] == ',')
                start = before - 1;
        }
        memmove(text + start, text + end, (size_t)(length - end));
        length -= end - start;
    }
    return length;
}
