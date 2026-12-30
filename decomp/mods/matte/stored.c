#include "stored.h"
#include "x70_json.h"
#include "fm_json_choices.h"
#include <string.h>

static const char *const modes[2] = {"off", "on"};
static const char *const shrinks[2] = {"on", "off"};            /* MATTE_SHRINK_ON and _OFF */
static const char *const colors[3] = {"white", "black", "gray_50"};
static const char *const pixel_names[3] = {"8_px", "64_px", "128_px"};
static const int pixel_borders[3] = {MATTE_BORDER_8_PX, MATTE_BORDER_64_PX, MATTE_BORDER_128_PX};

/* "1_percent" to "25_percent", without leading zeros, or a size in pixels. */
static int read_border(const struct x70_json *json, int token, int *border)
{
    char text[16];
    const char *at = text;
    int percent = 0, which;
    for (which = 0; which < 3; ++which) {
        if (FM_JsonTokenEquals(json, token, pixel_names[which])) {
            *border = pixel_borders[which];
            return 0;
        }
    }
    if (x70_json_string(json, token, text, sizeof text) < 0 || *at == '0') return -22;
    while (*at >= '0' && *at <= '9' && percent <= MATTE_BORDER_PERCENTS) percent = 10 * percent + *at++ - '0';
    if (percent < 1 || percent > MATTE_BORDER_PERCENTS || !FM_JsonStringEquals(at, (int)strlen(at), "_percent"))
        return -22;
    *border = MATTE_BORDER_PERCENT + percent;
    return 0;
}

/* "photo", or an object of exactly width and height, both 0 for the equal border. */
static int read_ratio(const struct x70_json *json, int token, struct matte_stored *read)
{
    if (FM_JsonTokenEquals(json, token, "photo")) {
        read->ratio = MATTE_RATIO_AS_PHOTO;
        return 0;
    }
    if (json->tokens[token].type != JSMN_OBJECT || json->tokens[token].size != 2 ||
        x70_json_integer(json, x70_json_find(json, token, "width"), &read->width) ||
        x70_json_integer(json, x70_json_find(json, token, "height"), &read->height) ||
        read->width < 0 || read->width > 65535 || read->height < 0 || read->height > 65535 ||
        !read->width != !read->height)
        return -22;
    read->ratio = read->width ? MATTE_RATIO_FIXED : MATTE_RATIO_EQUAL;
    return 0;
}

int matte_stored_read(const char *text, int length, struct matte_stored *out)
{
    /* The object, four pairs of strings, and ratio's key, object and two pairs. */
    jsmntok_t tokens[15];
    struct x70_json json;
    struct matte_stored read = MATTE_STORED_DEFAULT;
    int keys = 0, shrink = 0, found, token;
    if (x70_json_parse(&json, text, length, tokens, 15) || tokens[0].type != JSMN_OBJECT) return -22;
    if ((found = x70_json_enum(&json, "enabled", modes, 2, &read.enabled)) < 0) return -22;
    keys += found;
    if ((found = x70_json_enum(&json, "color", colors, 3, &read.color)) < 0) return -22;
    keys += found;
    if ((found = x70_json_enum(&json, "shrink", shrinks, 2, &shrink)) < 0) return -22;
    if (found) read.shrink = MATTE_SHRINK_ON + shrink;
    keys += found;
    if ((token = x70_json_find(&json, 0, "border")) >= 0) {
        if (read_border(&json, token, &read.border)) return -22;
        ++keys;
    }
    if ((token = x70_json_find(&json, 0, "ratio")) >= 0) {
        if (read_ratio(&json, token, &read)) return -22;
        ++keys;
    }
    if (keys != tokens[0].size) return -22;
    *out = read;
    return keys != 0;
}

static void write_key(struct x70_json_writer *writer, int *first, const char *key)
{
    x70_json_text(writer, *first ? "\"" : ",\"");
    x70_json_text(writer, key);
    x70_json_text(writer, "\":");
    *first = 0;
}

static void write_name(struct x70_json_writer *writer, int *first, const char *key, const char *name)
{
    write_key(writer, first, key);
    x70_json_text(writer, "\"");
    x70_json_text(writer, name);
    x70_json_text(writer, "\"");
}

int matte_stored_write(struct x70_json_writer *writer, const struct matte_stored *stored)
{
    const int percent = stored->border - MATTE_BORDER_PERCENT, fixed = stored->ratio == MATTE_RATIO_FIXED;
    int first = 1, which;
    for (which = 0; which < 3 && pixel_borders[which] != stored->border; ++which) {}
    if (stored->enabled < 0 || stored->enabled > 1 || stored->color < 0 || stored->color > MATTE_COLOR_GRAY_50 ||
        stored->shrink < MATTE_SHRINK_UNSAID || stored->shrink > MATTE_SHRINK_OFF || (which == 3 && (percent < 1 || percent > MATTE_BORDER_PERCENTS)) ||
        stored->ratio < MATTE_RATIO_EQUAL || stored->ratio > MATTE_RATIO_FIXED ||
        (fixed && (stored->width < 1 || stored->width > 65535 || stored->height < 1 || stored->height > 65535)))
        return -1;
    x70_json_text(writer, "{");
    if (stored->enabled) write_name(writer, &first, "enabled", modes[1]);
    if (stored->color != MATTE_COLOR_WHITE) write_name(writer, &first, "color", colors[stored->color]);
    if (which < 3) {
        write_name(writer, &first, "border", pixel_names[which]);
    } else if (stored->border != MATTE_BORDER_5_PERCENT) {
        write_key(writer, &first, "border");
        x70_json_text(writer, "\"");
        x70_json_int(writer, percent);
        x70_json_text(writer, "_percent\"");
    }
    if (stored->shrink) write_name(writer, &first, "shrink", shrinks[stored->shrink - MATTE_SHRINK_ON]);
    /* The ratio stands in every section that holds anything. */
    if (stored->ratio == MATTE_RATIO_AS_PHOTO) {
        write_name(writer, &first, "ratio", "photo");
    } else if (fixed || !first) {
        write_key(writer, &first, "ratio");
        x70_json_text(writer, "{\"width\":");
        x70_json_int(writer, fixed ? stored->width : 0);
        x70_json_text(writer, ",\"height\":");
        x70_json_int(writer, fixed ? stored->height : 0);
        x70_json_text(writer, "}");
    }
    x70_json_text(writer, "}");
    return writer->error ? -28 : 0;
}

/* A border in pixels on a longer side of 6000. */
static int on_6000(int border)
{
    return border > MATTE_BORDER_PERCENT ? 60 * (border - MATTE_BORDER_PERCENT) : border;
}

int matte_stored_nearest(int border, const int *offered, int count)
{
    int best = offered[0], best_away = 0, index;
    for (index = 0; index < count; ++index) {
        int away = on_6000(offered[index]) - on_6000(border);
        if (away < 0) away = -away;
        if (!index || away < best_away || (away == best_away && on_6000(offered[index]) < on_6000(best))) {
            best = offered[index];
            best_away = away;
        }
    }
    return best;
}
