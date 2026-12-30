/* The catalog's only stored state: per-LUT input overrides in
 * FUJIMOD/SETTINGS.JSN section "lut_inputs" (object path -> input name).
 * A save is requested only after a committed edit; the settings service owns
 * the card write and its idle gate. The engine's own section is not touched. */
#pragma GCC target("general-regs-only")
#include <string.h>
#include "x70mod.h"
#include "xpp_settings.h"
#include "fm_json.h"
#include "x70_json.h"
#include "internal.h"

#define INPUTS_MAX 16
#define INPUTS_BYTES 512
#define INPUTS_TOKENS (INPUTS_MAX * 2 + 8)

struct lut_input_override {
    unsigned char used, input;
    char path[LUT_PATH_BYTES];
};

X70_SHARED static struct lut_input_override inputs[INPUTS_MAX];
static struct lut_input_override candidate[INPUTS_MAX];
static char inputs_buffer[INPUTS_BYTES];
static jsmntok_t inputs_tokens[INPUTS_TOKENS];
static unsigned int lock;

static const char *input_name(unsigned char input)
{
    return input == LUT_INPUT_FLOG ? "F-LOG" : input == LUT_INPUT_LOGC3 ? "LOG C3" :
        input == LUT_INPUT_REC709 ? "REC.709" : "";
}

static int lock_inputs(void)
{
    return __sync_bool_compare_and_swap(&lock, 0, 1);
}

static void unlock_inputs(void)
{
    __sync_lock_release(&lock);
}

static int decode(const char *text, int length)
{
    struct x70_json document;
    int count = 0, key, end;
    if (length < 0 || length >= INPUTS_BYTES)
        return -22;
    if (x70_json_parse(&document, text, length, inputs_tokens, INPUTS_TOKENS))
        return -22;
    if (document.tokens[0].type != JSMN_OBJECT)
        return -22;
    memset(candidate, 0, sizeof candidate);
    end = x70_json_next(&document, 0);
    for (key = 1; key < end; ) {
        char path[LUT_PATH_BYTES], name[16];
        int input;
        if (x70_json_string(&document, key, path, sizeof path) < 0 || !path[0])
            return -22;
        if (x70_json_string(&document, key + 1, name, sizeof name) < 0)
            return -22;
        input = FM_Lut_input_from_text(name);
        if (input <= 0)
            return -22;
        if (count >= INPUTS_MAX)
            return -27;
        candidate[count].used = 1;
        candidate[count].input = (unsigned char)input;
        FM_Lut_copy(candidate[count].path, sizeof candidate[count].path, path);
        ++count;
        key = x70_json_next(&document, key);
    }
    if (!lock_inputs())
        return -16;
    memcpy(inputs, candidate, sizeof inputs);
    unlock_inputs();
    FM_Lut_inputs_changed();
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    int i, first = 1;
    x70_json_text(writer, "{");
    for (i = 0; i < INPUTS_MAX; ++i) {
        const char *name;
        if (!inputs[i].used)
            continue;
        name = input_name(inputs[i].input);
        if (!first)
            x70_json_text(writer, ",");
        first = 0;
        x70_json_quote(writer, inputs[i].path, (int)strlen(inputs[i].path));
        x70_json_text(writer, ":");
        x70_json_quote(writer, name, (int)strlen(name));
    }
    x70_json_text(writer, "}");
    return writer->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file lut_inputs_settings =
    X70_SETTINGS_SECTION("lut_inputs", decode, encode, inputs_buffer, sizeof inputs_buffer, 0);
XPP_SETTINGS_FILE(lut_inputs_settings);

int FM_Lut_inputs_override(const char *path)
{
    int i, input = 0;
    if (!path || !path[0] || !lock_inputs())
        return 0;
    for (i = 0; i < INPUTS_MAX; ++i)
        if (inputs[i].used && FM_Lut_same_text(inputs[i].path, path)) {
            input = inputs[i].input;
            break;
        }
    unlock_inputs();
    return input;
}

/* 0 on success (including "no such override" for LUT_INPUT_UNKNOWN). */
int FM_Lut_inputs_set(const char *path, unsigned char input)
{
    int i, free_slot = -1, changed = 0;
    if (!path || !path[0] || input > LUT_INPUT_REC709)
        return -1;
    if (!lock_inputs())
        return -1;
    for (i = 0; i < INPUTS_MAX; ++i) {
        if (inputs[i].used && FM_Lut_same_text(inputs[i].path, path)) {
            if (input == LUT_INPUT_UNKNOWN) {
                inputs[i].used = 0;
                changed = 1;
            } else if (inputs[i].input != input) {
                inputs[i].input = input;
                changed = 1;
            }
            break;
        }
        if (!inputs[i].used && free_slot < 0)
            free_slot = i;
    }
    if (i == INPUTS_MAX && input != LUT_INPUT_UNKNOWN) {
        if (free_slot < 0) {
            unlock_inputs();
            return -1;
        }
        inputs[free_slot].used = 1;
        inputs[free_slot].input = input;
        FM_Lut_copy(inputs[free_slot].path, sizeof inputs[free_slot].path, path);
        changed = 1;
    }
    unlock_inputs();
    if (changed)
        FM_NativeSettingsRequestSave(&lut_inputs_settings, 0);
    return 0;
}
