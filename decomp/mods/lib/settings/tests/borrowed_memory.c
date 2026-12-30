/* SETTINGS_BORROWED_MEMORY: what a document helper needs comes from the heap
 * and goes back when it returns. When the heap has none, the helper says so
 * (-16), never that the text is wrong, and the next call works. */
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "x70_json.h"
#include "target/fm_settings_platform.h"
#include "target/fm_settings_schedule.h"

enum { BUSY = -16, INVALID = -22 };
static int blocks, asked, fail_at, decoder_result;

void *FM_SettingsPlatform_allocate(unsigned int bytes)
{
    void *block;
    if (++asked == fail_at)
        return 0;
    block = malloc(bytes);
    assert(block);
    memset(block, 0xa5, bytes);
    ++blocks;
    return block;
}

void FM_SettingsPlatform_release(void *block)
{
    assert(block);
    free(block);
    --blocks;
}

static const char text[] = "{\"v\": 1, \"name\": \"Blue Hour\", \"color\": 3,"
    " \"overrides\": {\"xprocessor5\": {\"color\": -2}}}";
#define TEXT text, (int)sizeof text - 1

static int decode(const char *part, int length)
{
    assert(part[0] == '{' && part[length - 1] == '}');
    return decoder_result;
}

static int decode_color(const char *part, int length, void *context)
{
    (void)context;
    assert(length == (int)strlen("{\"color\": 3}") && !memcmp(part, "{\"color\": 3}", (size_t)length));
    return 0;
}

static bool color(const char *key, int length) { return length == 5 && !memcmp(key, "color", 5); }

static int member(void *context, const char *key, int key_length, int member_length)
{
    (void)key; (void)key_length; (void)member_length;
    ++*(int *)context;
    return 0;
}

static int visit(const struct x70_json *document, void *context)
{
    *(int *)context = document->tokens[0].size;
    return 0;
}

static int emit(struct x70_json_writer *writer, void *context)
{
    x70_json_int(writer, *(int *)context);
    return 0;
}

static int emit_object(struct x70_json_writer *writer, void *context)
{
    x70_json_text(writer, "{\"color\":");
    x70_json_int(writer, *(int *)context);
    x70_json_text(writer, "}");
    return 0;
}

static int rewrite(const struct x70_json *document, struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"name\":");
    x70_json_raw(writer, document->text + document->tokens[4].start - 1,
                 document->tokens[4].end - document->tokens[4].start + 2);
    x70_json_text(writer, "}");
    return 1;
}

/* Each document helper once: what it answers, and that it did its work when that is no error. */
enum { SECTION, SECTIONS, MEMBERS, WITH_OBJECT, DECODE_FIELDS, FILE_CHECK, EDIT, EDIT_FIELD, RESOLVE, INHERITED, OVERLAY,
       REWRITE, HELPERS };

static int use(int helper)
{
    static const char *const paths[] = {"overrides.xprocessor5", "absent"};
    static char out[2048];
    int start[2], size[2], status[2], count = 0, value = 4, n;
    memset(out, 0, sizeof out);
    switch (helper) {
    case SECTION:
        n = x70_json_section(TEXT, paths[0], start, size);
        assert(n < 0 || (n == 1 && !memcmp(text + *start, "{\"color\": -2}", (size_t)*size)));
        return n;
    case SECTIONS:
        n = x70_json_sections(TEXT, paths, 2, status, start, size);
        assert(n < 0 || (status[0] == 1 && !status[1]));
        return n;
    case MEMBERS:
        n = x70_json_members(TEXT, "", 0, member, &count);
        assert(count == (n < 0 ? 0 : 4));
        return n;
    case WITH_OBJECT:
        n = x70_json_with_object(TEXT, visit, &count);
        assert(count == (n < 0 ? 0 : 4));
        return n;
    case DECODE_FIELDS:
        return x70_json_decode_fields(TEXT, color, decode_color, 0);
    case FILE_CHECK:
        n = x70_json_file_check(TEXT, decode);
        assert(n < 0 || n == 1);
        return n;
    case EDIT:
        n = x70_json_edit(text, "xprocessor5", emit_object, &value, out, sizeof out);
        assert(n < 0 || (strstr(out, "Blue Hour") && strstr(out, "4") && !strstr(out, "-2")));
        return n;
    case EDIT_FIELD:
        n = x70_json_edit_field(text, "xprocessor5", "color", emit, &value, out, sizeof out);
        assert(n < 0 || (strstr(out, "Blue Hour") && strstr(out, "4") && !strstr(out, "-2")));
        return n;
    case RESOLVE:
        n = x70_json_resolve(TEXT, "xprocessor5", out, sizeof out);
        assert(n < 0 || (strstr(out, "-2") && !strstr(out, "overrides")));
        return n;
    case INHERITED:
        n = x70_json_inherited(TEXT, "xprocessor5", out, sizeof out);
        assert(n < 0 || (strstr(out, "3") && !strstr(out, "-2")));
        return n;
    case OVERLAY:
        n = x70_json_overlay(TEXT, "{\"color\": 4}", 12, out, sizeof out);
        assert(n < 0 || strstr(out, "\"color\":4"));
        return n;
    default:
        n = x70_json_rewrite(TEXT, rewrite, out, sizeof out);
        assert(n < 0 || !strcmp(out, "{\"name\":\"Blue Hour\"}"));
        return n;
    }
}

int main(void)
{
    /* The helpers that also need the layer buffer ask twice. */
    static const int asks[HELPERS] = {1, 1, 1, 1, 2, 2, 1, 2, 2, 1, 2, 2};
    static const char broken[] = "{\"color\": }";
    int helper;
    for (helper = 0; helper < HELPERS; ++helper) {
        fail_at = asked = 0;
        assert(use(helper) >= 0 && !blocks && asked == asks[helper]);
        for (fail_at = 1; fail_at <= asks[helper]; ++fail_at) {
            asked = 0;
            assert(use(helper) == BUSY && !blocks);
            asked = asks[helper];
            assert(use(helper) >= 0 && !blocks);
        }
    }
    fail_at = 0;

    /* A decoder's own refusal is told apart from a text it does not accept. */
    decoder_result = BUSY;
    assert(use(FILE_CHECK) == BUSY && !blocks);
    decoder_result = INVALID;
    assert(use(FILE_CHECK) == INVALID && !blocks);
    decoder_result = 0;
    assert(use(FILE_CHECK) == 1 && !blocks);
    assert(x70_json_file_check(broken, (int)sizeof broken - 1, decode) == INVALID && !blocks);

    /* A kept workspace serves the helpers without the heap, and goes back once. */
    fail_at = 1;
    asked = 0;
    assert(!x70_json_keepWorkspace(true) && !blocks);
    assert(x70_json_keepWorkspace(true) && blocks == 1);
    asked = 0;
    assert(use(SECTION) == 1 && x70_json_keepWorkspace(true) && !asked && blocks == 1);
    assert(use(RESOLVE) == BUSY && blocks == 1);
    assert(x70_json_keepWorkspace(false) && !blocks);
    assert(x70_json_keepWorkspace(false) && !blocks);
    return 0;
}
