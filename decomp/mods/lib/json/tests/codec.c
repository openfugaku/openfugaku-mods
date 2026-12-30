#include <assert.h>
#include <string.h>

#include "fm_json_choices.h"

/* Documents live on stock task stacks (the timer task runs card loaders): no scratch buffers. */
_Static_assert(sizeof(struct x70_json) <= 8 * sizeof(void *), "struct x70_json holds only its fields");

static const char *const levels[] = {"off", "weak", "a\\b\n"};
static const struct FM_JsonChoice choices[] = {
    {"effect", levels, 3, 0, NULL},
    {"b\"lue", levels, 3, 0, NULL},
};

static int emit_choices(struct x70_json_writer *writer)
{
    const int values[] = {1, 2};
    if (FM_JsonWriteChoices(writer, choices, 2, values) < 0)
        return -1;
    return x70_json_finish(writer);
}

static void check_string_members(void)
{
    static const char expected[] = "{\"effect\":\"weak\",\"b\\\"lue\":\"a\\\\b\\u000a\"}";
    char output[sizeof expected];
    struct x70_json_writer exact = X70_JSON_WRITER(output, sizeof output);
    struct x70_json_writer measure = X70_JSON_WRITER(NULL, sizeof output);
    struct x70_json_writer short_by_one = X70_JSON_WRITER(output, sizeof output - 1);
    assert(emit_choices(&measure) == (int)sizeof expected - 1);
    assert(emit_choices(&exact) == (int)sizeof expected - 1);
    assert(strcmp(output, expected) == 0);
    struct x70_json doc;
    jsmntok_t tokens[5];
    int values[2];
    assert(FM_JsonParse(&doc, output, sizeof expected - 1, tokens, 5, NULL) == 0);
    assert(FM_JsonReadChoices(&doc, choices, 2, values) == 0);
    assert(values[0] == 1 && values[1] == 2);
    assert(emit_choices(&short_by_one) < 0);
    assert(x70_json_finish(&short_by_one) < 0);
    assert(output[0] == '\0');
}

/* Match the choice reader and writer at the decoded name limit. */
static void check_long_choice(void)
{
    char value[129], output[160];
    const char *const names[] = {"off", value};
    const struct FM_JsonChoice field = {"effect", names, 2, 0, NULL};
    int selected = 1;
    memset(value, 'x', sizeof value - 1);
    value[127] = 0;
    for (int escaped = 0; escaped <= 1; ++escaped) {
        struct x70_json_writer w = X70_JSON_WRITER(output, sizeof output);
        struct x70_json json;
        jsmntok_t tokens[3];
        int index = -1;
        if (escaped)
            value[126] = '"';
        assert(FM_JsonWriteChoices(&w, &field, 1, &selected) == 0);
        int length = x70_json_finish(&w);
        assert(length > 0);
        assert(FM_JsonParse(&json, output, length, tokens, 3, NULL) == 0);
        assert(FM_JsonReadChoices(&json, &field, 1, &index) == 0);
        assert(index == selected);
    }
    value[127] = 'x';
    value[128] = 0;
    struct x70_json_writer w = X70_JSON_WRITER(output, sizeof output);
    assert(FM_JsonWriteChoices(&w, &field, 1, &selected) < 0);
    assert(x70_json_finish(&w) < 0 && output[0] == '\0');
    value[126] = 'x';
    assert(!FM_JsonStringEquals(value, 128, value));
}

int main(void)
{
    check_string_members();
    check_long_choice();
    const char text[] = "{\"key\":\"\\uD83D\\uDE00\",\"n\":12.0e1}";
    jsmntok_t tokens[16];
    struct x70_json json;
    char decoded[8];
    int number;

    assert(FM_JsonParse(&json, text, sizeof text - 1, tokens, 8, NULL) == 0);
    assert(x70_json_string(&json, x70_json_find(&json, 0, "key"), decoded, sizeof decoded) == 4);
    assert(strcmp(decoded, "\xf0\x9f\x98\x80") == 0);
    assert(x70_json_integer(&json, x70_json_find(&json, 0, "n"), &number) == 0);
    assert(number == 120);
    assert(FM_JsonTokenEquals(&json, x70_json_find(&json, 0, "key"), decoded));
    assert(!FM_JsonTokenEquals(&json, x70_json_find(&json, 0, "missing"), ""));
    assert(!FM_JsonTokenEquals(&json, x70_json_find(&json, 0, "n"), "12.0e1"));
    assert(!FM_JsonTokenEquals(&json, json.count, ""));

    const char flags[] = "[true,false,null,1,0,\"true\",\"false\",{}]";
    assert(FM_JsonParse(&json, flags, sizeof flags - 1, tokens, 16, NULL) == 0);
    assert(FM_JsonBoolean(&json, 1) == 1);
    assert(FM_JsonBoolean(&json, 2) == 0);
    assert(FM_JsonBoolean(&json, -1) == -22);
    for (int i = 3; i <= json.count; ++i)
        assert(FM_JsonBoolean(&json, i) == -22);

    const char duplicate[] = "{\"a\":1,\"\\u0061\":2}";
    assert(FM_JsonParse(&json, duplicate, sizeof duplicate - 1, tokens, 8, NULL) < 0);

    /* Escaped keys compare by decoded text, without a decode buffer in the document. */
    const char escaped_both[] = "{\"\\u00e9t\\u00e9\":1,\"\\u00E9t\\u00e9\":2}";
    assert(FM_JsonParse(&json, escaped_both, sizeof escaped_both - 1, tokens, 8, NULL) < 0);
    const char escaped_raw[] = "{\"\xc3\xa9t\xc3\xa9\":1,\"\\u00e9t\\u00e9\":2}";
    assert(FM_JsonParse(&json, escaped_raw, sizeof escaped_raw - 1, tokens, 8, NULL) < 0);
    const char distinct[] = "{\"\\u00e9t\\u00e9\":1,\"\\u00e9t\\u00e8\":2,\"\\u00e9t\":3,\"\\/\":4,\"/a\":5}";
    assert(FM_JsonParse(&json, distinct, sizeof distinct - 1, tokens, 16, NULL) == 0);
    assert(x70_json_find(&json, 0, "\xc3\xa9t\xc3\xa8") == 4);
    assert(x70_json_find(&json, 0, "\xc3\xa9t") == 6);
    assert(x70_json_find(&json, 0, "/") == 8);
    assert(x70_json_find(&json, 0, "\xc3\xa9") < 0);
    const char pair[] = "[{\"\\u00e9t\\u00e8\":1,\"x\":2},{\"\xc3\xa9t\xc3\xa8\":3,\"y\":4}]";
    assert(FM_JsonParse(&json, pair, sizeof pair - 1, tokens, 16, NULL) == 0);
    assert(FM_JsonFindKey(&json, 6, 2) == 8 && tokens[8].start == (int)(strchr(pair + 30, '3') - pair));
    assert(FM_JsonFindKey(&json, 1, 7) == 3);
    assert(FM_JsonFindKey(&json, 6, 4) < 0 && FM_JsonFindKey(&json, 1, 9) < 0 && FM_JsonFindKey(&json, 2, 2) < 0);
    assert(FM_JsonStringEquals("\\u00e9", 6, "\xc3\xa9"));
    assert(!FM_JsonStringEquals("\\u00e9", 6, "\xc3\xa9x"));
    assert(!FM_JsonStringEquals("\\u00e9x", 7, "\xc3\xa9"));
    assert(!FM_JsonStringEquals("\\u0000", 6, ""));
    assert(!FM_JsonStringEquals("\\u00e", 5, "\xc3\xa9"));
    const char nul_key[] = "{\"\\u0000\":1}";
    assert(FM_JsonParse(&json, nul_key, sizeof nul_key - 1, tokens, 8, NULL) < 0);
    /* An escaped key must decode to fewer than 128 bytes (31 emoji are 124, 32 are 128). */
    for (int count = 31; count <= 32; count++) {
        char key[2 + 32 * 12 + 4];
        int at = 0;
        key[at++] = '{'; key[at++] = '"';
        for (int i = 0; i < count; i++) { memcpy(key + at, "\\ud83d\\ude00", 12); at += 12; }
        memcpy(key + at, "\":1}", 4); at += 4;
        assert((FM_JsonParse(&json, key, at, tokens, 8, NULL) == 0) == (count == 31));
    }

    char output[32];
    struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
    x70_json_uint64(&writer, UINT64_MAX);
    assert(x70_json_finish(&writer) == 20);
    assert(strcmp(output, "18446744073709551615") == 0);

    struct x70_json_writer small = X70_JSON_WRITER(output, 3);
    x70_json_quote(&small, "a", 2);
    assert(x70_json_finish(&small) < 0);
    assert(output[0] == '\0');
    return 0;
}
