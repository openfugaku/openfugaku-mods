#include "fm_recipe_bundle_json.h"
#include <string.h>

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c; }

static int same_text(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (upper((unsigned char)a[i]) != upper((unsigned char)b[i])) return 0;
    return 1;
}

static size_t skip_space(const char *s, size_t n, size_t i)
{
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    return i;
}

/* From after an opening quote to the closing one. */
static size_t string_end(const char *s, size_t n, size_t i)
{
    while (i < n && s[i] != '"') i += s[i] == '\\' && i + 1 < n ? 2 : 1;
    return i < n ? i : n;
}

/* Where the value of a member of the document itself begins, or n. */
static size_t find_value(const char *s, size_t n, const char *key)
{
    const size_t key_length = strlen(key);
    int depth = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s[i] == '{' || s[i] == '[') ++depth;
        else if (s[i] == '}' || s[i] == ']') {
            if (--depth <= 0) break;     /* what follows the object is not in it */
        }
        else if (s[i] == '"') {
            const size_t start = i + 1;
            i = string_end(s, n, start);
            if (depth != 1 || i - start != key_length || memcmp(s + start, key, key_length)) continue;
            const size_t colon = skip_space(s, n, i + 1);
            if (colon < n && s[colon] == ':') return skip_space(s, n, colon + 1);   /* else a value with this text */
        }
    }
    return n;
}

int FM_RecipeBundle_findString(const char *json, size_t length, const char *key, size_t *start, size_t *end)
{
    const size_t at = find_value(json, length, key);
    if (at >= length || json[at] != '"') return 0;
    *start = at + 1;
    *end = string_end(json, length, at + 1);
    return *end < length;
}

int FM_RecipeBundle_string(const char *json, size_t length, const char *key, char *out, size_t capacity)
{
    size_t start, end, n = 0;
    if (!FM_RecipeBundle_findString(json, length, key, &start, &end)) return 0;
    for (size_t i = start; i < end; ++i) {
        if (json[i] == '\\' && i + 1 < end) ++i;
        if (n + 1 >= capacity) return 0;
        out[n++] = json[i];
    }
    out[n] = 0;
    return 1;
}

static int ends_with(const char *s, const char *suffix)
{
    const size_t n = strlen(s), m = strlen(suffix);
    return n >= m && same_text(s + n - m, suffix, m);
}

static int is(const char *s, const char *word) { return strlen(s) == strlen(word) && same_text(s, word, strlen(word)); }

int FM_RecipeBundle_needsLut(const char *json, size_t length)
{
    char value[64];
    size_t start, end;
    const size_t at = find_value(json, length, "lut");
    /* The object form (recipe.schema.json) names no LUT until its source is set. */
    if (at < length && json[at] == '{' && FM_RecipeBundle_findString(json + at, length - at, "source", &start, &end) &&
        (!FM_RecipeBundle_string(json + at, length - at, "source", value, sizeof value) || !is(value, "none"))) return 1;
    if (FM_RecipeBundle_findString(json, length, "lut", &start, &end) &&
        (!FM_RecipeBundle_string(json, length, "lut", value, sizeof value) ||
         !(is(value, "") || is(value, "0") || is(value, "off") || is(value, "none")))) return 1;
    return FM_RecipeBundle_string(json, length, "film_simulation", value, sizeof value) &&
        ((strlen(value) > 4 && same_text(value, "lut:", 4)) || ends_with(value, ".lut") || ends_with(value, ".cube") ||
         ends_with(value, ".cub"));
}

int FM_RecipeBundle_fileId(const char *name)
{
    int id = 0;
    for (int i = 0; i < 3; ++i) {
        if (name[i] < '0' || name[i] > '9') return -1;
        id = id * 10 + name[i] - '0';
    }
    return id >= FM_RECIPE_BUNDLE_FILM_FIRST && id <= FM_RECIPE_BUNDLE_FILM_LAST ? id : -1;
}

int FM_RecipeBundle_filmId(const char *name)
{
    const size_t n = strlen(name);
    if (n < 7 || n >= FM_RECIPE_BUNDLE_FILE || !(ends_with(name, ".jsn") || ends_with(name, ".jso"))) return -1;
    return FM_RecipeBundle_fileId(name);
}

void FM_RecipeBundle_filmFile(int id, const char *film, size_t length, char out[FM_RECIPE_BUNDLE_FILE])
{
    size_t start = 0, end = 0, n = 3;
    out[0] = (char)('0' + id / 100 % 10);
    out[1] = (char)('0' + id / 10 % 10);
    out[2] = (char)('0' + id % 10);
    if (FM_RecipeBundle_findString(film, length, "name", &start, &end))
        for (size_t i = start; i < end && n < 8; ++i) {
            const int c = upper((unsigned char)film[i]);
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out[n++] = (char)c;
        }
    if (n == 3) {
        memcpy(out + 3, "FILM", 4);
        n = 7;
    }
    memcpy(out + n, ".JSN", 5);
}

int FM_RecipeBundle_setFilm(char *json, size_t *length, size_t capacity, const char *file)
{
    static const char member[] = "\"film_simulation\":\"";
    const size_t name = strlen(file);
    size_t start, end;
    if (FM_RecipeBundle_findString(json, *length, "film_simulation", &start, &end)) {
        if (*length - (end - start) + name >= capacity) return 0;
        memmove(json + start + name, json + end, *length - end + 1);
        memcpy(json + start, file, name);
        *length += name - (end - start);
        return 1;
    }
    start = skip_space(json, *length, 0);
    if (start >= *length || json[start] != '{' || find_value(json, *length, "film_simulation") < *length) return 0;
    ++start;
    end = skip_space(json, *length, start);
    if (end >= *length) return 0;
    const size_t more = sizeof member - 1 + name + 1 + (json[end] != '}');
    if (*length + more >= capacity) return 0;
    memmove(json + start + more, json + start, *length - start + 1);
    memcpy(json + start, member, sizeof member - 1);
    memcpy(json + start + sizeof member - 1, file, name);
    json[start + sizeof member - 1 + name] = '"';
    if (more > sizeof member + name) json[start + more - 1] = ',';
    *length += more;
    return 1;
}
