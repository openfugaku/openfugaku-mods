#include "saved_ids.h"
#include "fm_json.h"
#include "x70_json.h"

/* The object, its key, the array and one per id. */
enum { TOKENS = 108 };

bool HideFilms_decodeIds(const char *text, int length, struct saved_ids *saved)
{
    static jsmntok_t tokens[TOKENS] X70_JSON_SCRATCH(hide_films_tokens);
    struct saved_ids fresh = {0};
    struct x70_json json;
    int array, at, id;
    unsigned int k;
    if (x70_json_parse(&json, text, length, tokens, TOKENS) < 0 || tokens[0].type != JSMN_OBJECT)
        return false;
    array = x70_json_find(&json, 0, "hidden");
    if (tokens[0].size != (array < 0 ? 0 : 1) || (array >= 0 && tokens[array].type != JSMN_ARRAY))
        return false;
    fresh.listed = array >= 0;
    for (at = array + 1; fresh.listed && at < x70_json_next(&json, array); at = x70_json_next(&json, at)) {
        if (x70_json_integer(&json, at, &id) < 0 || id < 0 || id > 0xffff)
            return false;
        if ((unsigned int)id < FM_FILMS_ID_LIMIT) {
            if (fresh.films[id / 32] >> (id % 32) & 1u)
                return false;
            fresh.films[id / 32] |= 1u << (id % 32);
            continue;
        }
        for (k = 0; k < fresh.kept_count; ++k)
            if (fresh.kept[k] == id)
                return false;
        if (fresh.kept_count == sizeof fresh.kept / sizeof fresh.kept[0])
            return false;
        fresh.kept[fresh.kept_count++] = (unsigned short)id;
    }
    *saved = fresh;
    return true;
}

static void item(struct x70_json_writer *writer, int id, bool *first)
{
    if (!*first)
        x70_json_text(writer, ",");
    x70_json_int(writer, id);
    *first = false;
}

int HideFilms_encodeIds(const struct saved_ids *saved, struct x70_json_writer *writer)
{
    bool first = true;
    unsigned int k;
    if (!saved->listed) {
        x70_json_text(writer, "{}");
        return writer->error;
    }
    x70_json_text(writer, "{\"hidden\":[");
    for (k = 0; k < FM_FILMS_ID_LIMIT; ++k)
        if (saved->films[k / 32] >> (k % 32) & 1u)
            item(writer, (int)k, &first);
    for (k = 0; k < saved->kept_count; ++k)
        item(writer, saved->kept[k], &first);
    x70_json_text(writer, "]}");
    return writer->error;
}
