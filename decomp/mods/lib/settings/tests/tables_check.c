/* What x70_json_parse_fields accepts, refuses, stores and reports, for each kind of table row. */
#include "x70_json_builtins.h"
#include <assert.h>
#include <stdio.h>

extern char x70_json_error_key[128];
extern int x70_json_error_offset;

typedef struct { int32_t width; uint8_t mode; } item_t;
typedef struct { uint64_t n; item_t items[2]; } items_t;
typedef struct { uint64_t n; uint8_t items[3]; } bytes_t;
typedef struct { int32_t level; bool on; } inner_t;
typedef struct {
    int16_t level; uint32_t size; uint8_t mode; bool on; char name[5], id[4]; double gain;
    inner_t inner; items_t items; bytes_t bytes;
} root_t;

static const char modes[] = "off\0weak\0strong\0";
static const struct x70_json_range level = {-5, 5}, size = {1, UINT32_MAX}, byte = {0, 200};
static const double gains[] = {-1.5, 2};
static const struct x70_json_field inner_fields[] = {
    X70_JSON_FIELD(inner_t, level, "level", SIGNED, 4, &level, X70_JSON_REQUIRED),
    X70_JSON_FIELD(inner_t, on, "on", BOOLEAN, 0, 0, 0),
};
static const struct x70_json_field item_fields[] = {
    X70_JSON_FIELD(item_t, width, "width", SIGNED, 4, &level, 0),
    X70_JSON_FIELD(item_t, mode, "mode", ENUM, 1, modes, 0),
};
static const item_t item_defaults = {.width = 3, .mode = 1};
static const struct x70_json_array items = {X70_JSON_ITEM(items_t, OBJECT, 2, item_fields), &item_defaults};
static const struct x70_json_array bytes = {X70_JSON_ITEM(bytes_t, UNSIGNED, 1, &byte), 0};
static const struct x70_json_field fields[] = {
    X70_JSON_FIELD(root_t, level, "level", SIGNED, 2, &level, 0),
    X70_JSON_FIELD(root_t, size, "size", UNSIGNED, 4, &size, 0),
    X70_JSON_FIELD(root_t, mode, "mode", ENUM, 1, modes, 0),
    X70_JSON_FIELD(root_t, on, "on", BOOLEAN, 0, 0, 0),
    X70_JSON_FIELD(root_t, name, "name", STRING, 4, 0, 0),
    X70_JSON_FIELD(root_t, id, "id", STRING, 3, 0, X70_JSON_OPTION),
    X70_JSON_FIELD(root_t, gain, "gain", NUMBER, 0, gains, 0),
    X70_JSON_FIELD(root_t, inner, "inner", OBJECT, 2, inner_fields, 0),
    X70_JSON_FIELD(root_t, items, "items", ARRAY, 2, &items, 0),
    X70_JSON_FIELD(root_t, bytes, "bytes", ARRAY, 3, &bytes, 0),
};
static const struct x70_json_field strict = {"root", fields, 0, X70_JSON_SHAPE(OBJECT, 10, 0)};
static const struct x70_json_field open = {"root", fields, 0, X70_JSON_SHAPE(OBJECT, 10, X70_JSON_OPTION)};
static const root_t start = {.level = 2, .size = 9, .mode = 1, .name = "long", .id = "abc",
                             .items = {1, {{5, 3}, {4, 2}}}};
static root_t out;

static bool parse(const struct x70_json_field *root, bool overlay, const char *text)
{
    static jsmntok_t tokens[64];
    parse_state_t state;
    out = start;
    x70_json_error_key[0] = 0;
    x70_json_error_offset = -1;
    return builtin_parse_json_string(&state, tokens, 64, text, strlen(text)) ||
           x70_json_parse_fields(&state, overlay, root, &out);
}

static const struct { const char *text, *key, *at; } refused[] = {
    {"{\"level\":6}", "level", "6"},
    {"{\"level\":-6}", "level", "-6"},
    {"{\"level\":\"2\"}", "level", "2\""},
    {"{\"size\":0}", "size", "0"},
    {"{\"size\":4294967296}", "size", "4294967296"},
    {"{\"size\":18446744073709551615}", "size", "18446744073709551615"},
    {"{\"mode\":\"of\"}", "mode", "of\""},
    {"{\"mode\":\"\"}", "mode", "\"}"},
    {"{\"on\":1}", 0, 0},
    {"{\"on\":\"true\"}", "on", "true"},
    {"{\"name\":\"longer\"}", 0, 0},
    {"{\"id\":\"\"}", 0, 0},
    {"{\"gain\":2.5}", "gain", "2.5"},
    {"{\"other\":1}", "root", "other"},
    {"{\"on\":true,\"on\":true}", 0, 0},
    {"{\"inner\":{}}", "inner", "{}"},
    {"{\"inner\":{\"on\":true}}", "inner", "{\"on"},
    {"{\"inner\":{\"level\":9}}", "level", "9"},
    {"{\"items\":[{},{},{}]}", "items", "[{"},
    {"{\"items\":[{},{\"width\":7}]}", "width", "7"},
    {"{\"items\":[3]}", "items", "3"},
    {"{\"bytes\":[1,201]}", "bytes", "201"},
    {"[]", "root", "[]"},
};

int main(void)
{
    unsigned int i;

    for (i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        const char *text = refused[i].text;
        if (!parse(&strict, false, text)) { printf("accepted %s\n", text); return 1; }
        if (!refused[i].key) continue;     /* refused without its own report */
        if (strcmp(x70_json_error_key, refused[i].key) ||
            x70_json_error_offset != (int)(strstr(text, refused[i].at) - text)) {
            printf("%s: reported %s at %d\n", text, x70_json_error_key, x70_json_error_offset);
            return 1;
        }
    }

    /* Absent members keep what out held. */
    assert(!parse(&strict, false, "{}") && !memcmp(&out, &start, sizeof out));
    assert(!parse(&strict, false, "{\"level\":-5,\"size\":4294967295,\"mode\":\"strong\",\"on\":true,\"gain\":-1.5,"
                                  "\"inner\":{\"on\":true,\"level\":5},\"bytes\":[200,0]}"));
    assert(out.level == -5 && out.size == UINT32_MAX && out.mode == 3 && out.on && out.gain == -1.5);
    assert(out.inner.level == 5 && out.inner.on && out.bytes.n == 2 && out.bytes.items[0] == 200);
    /* No rest of the longer default stays behind a string. */
    assert(!parse(&strict, false, "{\"name\":\"a\",\"id\":\"b\"}") && !memcmp(out.name, "a\0\0\0", 5) && !strcmp(out.id, "b"));
    /* An item that leaves members out has the item defaults, or its base's values in an overlay. */
    assert(!parse(&strict, false, "{\"items\":[{},{\"width\":-1}]}") && out.items.n == 2);
    assert(out.items.items[0].width == 3 && out.items.items[0].mode == 1);
    assert(out.items.items[1].width == -1 && out.items.items[1].mode == 1);
    assert(!parse(&strict, true, "{\"items\":[{},{\"width\":-1}]}"));
    assert(out.items.items[0].width == 5 && out.items.items[0].mode == 3 && out.items.items[1].mode == 2);
    /* An open object skips unknown members, whatever they hold. */
    assert(!parse(&open, false, "{\"other\":{\"level\":[9,{}]},\"level\":1}") && out.level == 1);
    return 0;
}
