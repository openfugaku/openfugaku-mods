#include "settings_service.h"

#include <limits.h>
#include <string.h>

enum { KEY_CAPACITY = 128 };

struct Section {
    int token;
    int parent;
    const char *missing;
};

static const char *key_part(const char *path, char key[KEY_CAPACITY])
{
    const char *end = strchr(path, '.');
    const size_t length = end ? (size_t)(end - path) : strlen(path);
    if (!length || length >= KEY_CAPACITY)
        return NULL;
    memcpy(key, path, length);
    key[length] = '\0';
    return end ? end + 1 : path + length;
}

static struct Section locate(const struct x70_json *json, const char *path)
{
    int token = 0;
    while (*path) {
        char key[KEY_CAPACITY];
        const char *next = key_part(path, key);
        if (!next || json->tokens[token].type != JSMN_OBJECT)
            return (struct Section){.token = -2};
        const int child = x70_json_find(json, token, key);
        if (child < 0)
            return (struct Section){.token = -1, .parent = token, .missing = path};
        path = next;
        token = child;
    }
    return (struct Section){.token = token};
}

static void bounds(const struct x70_json *json, int token, int *start, int *end)
{
    const jsmntok_t *entry = &json->tokens[token];
    const bool quoted = entry->type == JSMN_STRING;
    *start = entry->start - quoted;
    *end = entry->end + quoted;
}

bool FM_SettingsParseDocument(struct FM_Settings *settings, struct x70_json *json,
                              const char *bytes, size_t length)
{
    json->count = JSMN_ERROR_NOMEM;
    return length <= settings->capacity && length <= INT_MAX &&
        !FM_JsonParse(json, bytes, (int)length, settings->tokens, settings->token_count, NULL) &&
        json->tokens[0].type == JSMN_OBJECT;
}

int FM_SettingsFindSection(const struct x70_json *json, const char *path,
                           const char **bytes, size_t *length)
{
    const struct Section section = locate(json, path);
    if (section.token < 0)
        return section.token == -1 ? 0 : -1;
    if (!*path) {
        *bytes = json->text;
        *length = (size_t)json->length;
    } else {
        int start, end;
        bounds(json, section.token, &start, &end);
        *bytes = json->text + start;
        *length = (size_t)(end - start);
    }
    return 1;
}

static bool append_section(struct x70_json_writer *writer, const char *path,
                           const char *patch, size_t length)
{
    unsigned int parents = 0;
    while (*path) {
        char key[KEY_CAPACITY];
        path = key_part(path, key);
        if (!path)
            return false;
        x70_json_quote(writer, key, sizeof key);
        x70_json_text(writer, ":");
        if (*path) {
            x70_json_text(writer, "{");
            ++parents;
        }
    }
    x70_json_raw(writer, patch, (int)length);
    for (unsigned int i = 0; i < parents; ++i)
        x70_json_text(writer, "}");
    return true;
}

enum FM_SettingsFailure FM_SettingsRewriteSection(struct FM_Settings *settings,
    const char *source, size_t length, const char *path, const char *patch,
    size_t patch_length, char *out, size_t *written)
{
    struct x70_json json;
    if (settings->capacity > INT_MAX || patch_length >= settings->capacity)
        return FM_SETTINGS_CAPACITY;
    memcpy(out, patch, patch_length);
    /* The strict tokenizer expects a delimiter after a top-level scalar. */
    out[patch_length] = ' ';
    if (FM_JsonParse(&json, out, (int)patch_length + 1, settings->tokens, settings->token_count, NULL))
        return json.count == JSMN_ERROR_NOMEM ? FM_SETTINGS_CAPACITY : FM_SETTINGS_CODEC;
    if (!*path) {
        if (json.tokens[0].type != JSMN_OBJECT)
            return FM_SETTINGS_CODEC;
        *written = patch_length;
        return FM_SETTINGS_SUCCESS;
    }
    if (!FM_SettingsParseDocument(settings, &json, source, length))
        return FM_SETTINGS_CODEC;

    const struct Section section = locate(&json, path);
    struct x70_json_writer writer = X70_JSON_WRITER(out, (int)settings->capacity);
    int start, end;
    if (section.token >= 0) {
        bounds(&json, section.token, &start, &end);
        x70_json_raw(&writer, source, start);
        x70_json_raw(&writer, patch, (int)patch_length);
    } else if (section.missing) {
        const jsmntok_t *parent = &json.tokens[section.parent];
        end = parent->end - 1;
        x70_json_raw(&writer, source, end);
        if (parent->size)
            x70_json_text(&writer, ",");
        if (!append_section(&writer, section.missing, patch, patch_length))
            return FM_SETTINGS_CODEC;
    } else {
        return FM_SETTINGS_CODEC;
    }
    x70_json_raw(&writer, source + end, (int)length - end);
    const int result = x70_json_finish(&writer);
    if (result < 0)
        return FM_SETTINGS_CAPACITY;
    if (!FM_SettingsParseDocument(settings, &json, out, (size_t)result))
        return json.count == JSMN_ERROR_NOMEM ? FM_SETTINGS_CAPACITY : FM_SETTINGS_CODEC;
    *written = (size_t)result;
    return FM_SETTINGS_SUCCESS;
}
