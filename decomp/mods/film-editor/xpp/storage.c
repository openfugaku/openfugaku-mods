/* XPP changes only the editable film fields. The other fields, including
 * other processor overrides, are carried through by the shared JSON merger. */
#include <string.h>
#include "x70mod.h"
#include "film_sims.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "fm_film_document.h"
#include "editor.h"

static void append_array(struct x70_json_writer *writer, const char *key, const int *values, int count)
{
    x70_json_quote(writer, key, (int)strlen(key) + 1);
    x70_json_text(writer, ":[");
    for (int i = 0; i < count; ++i) {
        if (i) x70_json_text(writer, ",");
        x70_json_int(writer, values[i]);
    }
    x70_json_text(writer, "]");
}

static void append_curve(struct x70_json_writer *writer, const struct film_recipe *recipe)
{
    int i;
    x70_json_text(writer, "\"tone_curve\":{\"combined\":{\"widths\":[");
    for (i = 0; i < 9; ++i) {
        if (i) x70_json_text(writer, ",");
        x70_json_int(writer, recipe->segments[i]);
    }
    x70_json_text(writer, "],\"points\":[");
    for (i = 0; i < 28; ++i) {
        if (i) x70_json_text(writer, ",");
        x70_json_int(writer, recipe->points[i]);
    }
    x70_json_text(writer, "]}}");
}

/* films/files formats one document at a time. Keep its task's stack clear for
 * the nested schema parser and overlay merge. The parsed source is needed
 * only until the patch writer starts. */
static union {
    struct film_user previous;
    char patch[768];
} format_scratch;

/* The stock mode-1 write may retain an older file's size. Keep the same
 * padded size as the shared editor's existing film writer. */
int FM_FilmEditor_format(const struct film_user *film, const struct film_recipe *original,
                         const char *source, char *out, int capacity)
{
    char *patch = format_scratch.patch;
    struct x70_json_writer writer = X70_JSON_WRITER(patch, sizeof format_scratch.patch);
    const struct film_recipe *r = &film->recipe;
    int length = source ? (int)strlen(source) : 0, envelope = 0, first = 1, bytes;
    int renamed = !source;
    if (capacity < FILM_TEXT_SIZE) return -22;
    if (source) {
        struct film_user *previous = &format_scratch.previous;
        int start, size;
        memset(previous, 0, sizeof *previous);
        if (FM_FilmDocument_parse(previous, source, length) ||
            memcmp(&previous->recipe, original, sizeof *original))
            return -22;
        renamed = strcmp(previous->name, film->name) != 0;
        envelope = x70_json_section(source, length, "overrides", &start, &size);
        if (envelope < 0) return envelope;
    }

    x70_json_text(&writer, "{");
    if (envelope)
        x70_json_text(&writer, "\"overrides\":{\"" X70_SETTINGS_PROCESSOR "\":{");
    if (renamed) {
        x70_json_text(&writer, "\"name\":");
        x70_json_quote(&writer, film->name, sizeof film->name);
        first = 0;
    }
    if (r->chroma[0] != 0x7fff && (!source || memcmp(original->chroma, r->chroma, sizeof r->chroma))) {
        if (!first) x70_json_text(&writer, ",");
        int chroma[4];
        for (int i = 0; i < 4; ++i) chroma[i] = r->chroma[i];
        append_array(&writer, "chroma", chroma, 4);
        first = 0;
    }
    if (r->points[0] != 0x7fff && (!source || memcmp(original->points, r->points, sizeof r->points) ||
            memcmp(original->segments, r->segments, sizeof r->segments))) {
        if (!first) x70_json_text(&writer, ",");
        append_curve(&writer, r);
        first = 0;
    }
    if (r->matrix[0] != 0x7fff && (!source || memcmp(original->matrix, r->matrix, sizeof r->matrix))) {
        int matrix[9];
        for (int i = 0; i < 9; ++i) matrix[i] = r->matrix[i];
        if (!first) x70_json_text(&writer, ",");
        append_array(&writer, "matrix", matrix, 9);
        first = 0;
    }
    int bounds = source ? memcmp(original->bounds, r->bounds, sizeof r->bounds) : r->bounds[3] != 0;
    int shift = r->corrections[0] != 0x7fff &&
        (!source || memcmp(original->corrections, r->corrections, sizeof r->corrections));
    int gain = r->gains[0] != 0x7fff && (!source || memcmp(original->gains, r->gains, sizeof r->gains));
    if (bounds || shift || gain) {
        int values[5];
        x70_json_text(&writer, first ? "\"luma\":{" : ",\"luma\":{");
        if (bounds) {
            for (int i = 0; i < 4; ++i) values[i] = r->bounds[i];
            append_array(&writer, "bounds", values, 4);
        }
        if (shift) {
            if (bounds) x70_json_text(&writer, ",");
            for (int i = 0; i < 5; ++i) values[i] = r->corrections[i];
            append_array(&writer, "shift", values, 5);
        }
        if (gain) {
            if (bounds || shift) x70_json_text(&writer, ",");
            for (int i = 0; i < 5; ++i) values[i] = r->gains[i];
            append_array(&writer, "gain", values, 5);
        }
        x70_json_text(&writer, "}");
    }
    if (envelope) x70_json_text(&writer, "}}");
    x70_json_text(&writer, "}");
    bytes = x70_json_finish(&writer);
    if (bytes < 0) return bytes;
    if (source) bytes = x70_json_overlay(source, length, patch, bytes, out, capacity);
    else memcpy(out, patch, (unsigned int)bytes + 1);
    if (bytes < 0) return bytes;
    if (bytes > FILM_TEXT_SIZE - 2) return -28;
    memset(out + bytes, '\n', FILM_TEXT_SIZE - 2 - (unsigned int)bytes);
    out[FILM_TEXT_SIZE - 2] = 0;
    return FILM_TEXT_SIZE - 2;
}
