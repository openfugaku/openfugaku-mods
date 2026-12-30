/* The roll in FUJIMOD/SETTINGS.JSN:
 *   "disposable": {"roll": 27, "recipe": 4, "left": 13, "unwound": 1, "screen": 1, "wind": 1}
 * Each SD card keeps its own roll: decoding replaces all of it, so nothing of
 * another SD card's roll crosses a change. A field that is 0 is omitted,
 * except "roll", "left" and "screen".
 * "paused" is a roll that was left; "unwound" means a picture was taken and
 * the film is not advanced yet. "test_roll" (read, never written) is the
 * exposure count a new roll takes instead of the chosen size. Unknown keys
 * are ignored.
 *
 * The keys no menu offers now (look, was, was_slot, the per-roll effects,
 * focus, zone, the screen options, diptych, pre_roll, restore, ended_look,
 * ended_slot) come from an earlier FILM CAMERA MODE. They are read, kept in
 * the roll and written back, so an SD card that holds them keeps them. */
#include <string.h>
#include "disposable.h"
#include "fm_json.h"
#include "x70_json.h"

#define TOKENS 56

/* The roll's fields, and the pre-roll text quoted (its escaped length is
 * below PRE_ROLL_TEXT). */
#define PRE_ROLL_TEXT 1024
static char buffer[384 + PRE_ROLL_TEXT];
struct roll disposable = {.options = {[ROLL_SCREEN] = 1}};    /* an SD card without the section */
static char pre_text[PRE_ROLL_TEXT];
static int restore_due;
static char ended_look[ROLL_FILE];
static int ended_slot;

enum { F_ROLL, F_RECIPE, F_LEFT, F_TEST, F_WAS_SLOT, F_DIPTYCH, F_PAUSED, F_RESTORE, F_ENDED_SLOT, F_UNWOUND, F_OPTIONS,
       FIELDS = F_OPTIONS + ROLL_OPTIONS };
static const char *const fields[FIELDS] = {
    "roll", "recipe", "left", "test_roll", "was_slot", "diptych", "paused", "restore", "ended_slot", "unwound",
    "stamp", "grain", "leaks", "border", "focus", "zone", "screen", "style", "wind", "color", "live",
};

static int valid_file(const char *file)
{
    int i;
    for (i = 0; file[i]; ++i)
        if (file[i] <= ' ' || file[i] == '"' || file[i] == '\\' || file[i] == '/') return 0;
    return 1;
}

static int read_file(const struct x70_json *json, const char *key, char *out)
{
    int token = x70_json_find(json, 0, key);
    out[0] = 0;
    if (token < 0) return 0;
    if (x70_json_string(json, token, out, ROLL_FILE) < 0 || !valid_file(out)) {
        out[0] = 0;
        return -22;
    }
    return 0;
}

static int decode(const char *text, int length)
{
    struct x70_json json;
    jsmntok_t tokens[TOKENS];
    int values[FIELDS] = {[F_OPTIONS + ROLL_SCREEN] = 1}, i, token;
    char look[ROLL_FILE], was[ROLL_FILE], ended[ROLL_FILE];
    if (x70_json_parse(&json, text, length, tokens, TOKENS) < 0 || tokens[0].type != JSMN_OBJECT)
        return -22;
    for (i = 0; i < FIELDS; ++i) {
        token = x70_json_find(&json, 0, fields[i]);
        if (token >= 0 && x70_json_integer(&json, token, &values[i]) < 0) return -22;
    }
    if (read_file(&json, "look", look) < 0 || read_file(&json, "was", was) < 0 ||
        read_file(&json, "ended_look", ended) < 0)
        return -22;
    if (!roll_valid_size(values[F_ROLL]) || values[F_RECIPE] < 0 || values[F_RECIPE] > ROLL_SLOTS ||
        values[F_LEFT] < 0 || values[F_LEFT] > ROLL_MAX || values[F_TEST] < 0 || values[F_TEST] > ROLL_MAX ||
        values[F_WAS_SLOT] < 0 || values[F_WAS_SLOT] > ROLL_SLOTS || values[F_DIPTYCH] < 0 || values[F_DIPTYCH] > 1 || values[F_PAUSED] < 0 || values[F_PAUSED] > 1 ||
        values[F_RESTORE] < 0 || values[F_RESTORE] > 1 || values[F_ENDED_SLOT] < 0 || values[F_ENDED_SLOT] > ROLL_SLOTS ||
        values[F_UNWOUND] < 0 || values[F_UNWOUND] > 1)
        return -22;
    for (i = 0; i < ROLL_OPTIONS; ++i)
        if (values[F_OPTIONS + i] < 0 || values[F_OPTIONS + i] >= roll_option_counts[i]) values[F_OPTIONS + i] = 0;
    if (values[F_ROLL] == 0) values[F_LEFT] = 0;
    disposable.size = values[F_ROLL];
    disposable.slot = values[F_RECIPE];
    disposable.test_size = values[F_TEST];
    disposable.was_slot = values[F_WAS_SLOT];
    disposable.diptych = values[F_DIPTYCH];
    disposable.paused = values[F_PAUSED] && values[F_LEFT];
    for (i = 0; i < ROLL_OPTIONS; ++i) disposable.options[i] = values[F_OPTIONS + i];
    disposable.unwound = values[F_UNWOUND] && values[F_LEFT] && values[F_OPTIONS + ROLL_WIND];
    disposable.wind_clicks = disposable.wind_pending = 0;
    memcpy(disposable.look, look, ROLL_FILE);
    memcpy(disposable.was, was, ROLL_FILE);
    __sync_synchronize();
    disposable.left = values[F_LEFT];
    /* A text that does not fit is none. A restore is due only without a running roll. */
    token = x70_json_find(&json, 0, "pre_roll");
    if (token < 0 || x70_json_string(&json, token, pre_text, PRE_ROLL_TEXT) < 0)
        pre_text[0] = 0;
    memcpy(ended_look, ended, ROLL_FILE);
    ended_slot = values[F_ENDED_SLOT];
    __sync_synchronize();
    restore_due = values[F_RESTORE] && !roll_running(&disposable);
    disposable_loaded();
    return 1;
}

/* Every field after "roll", which comes first. */
static void put_int(struct x70_json_writer *writer, const char *key, int value)
{
    x70_json_text(writer, ",");
    x70_json_quote(writer, key, 32);
    x70_json_text(writer, ":");
    x70_json_int(writer, value);
}

static void put_file(struct x70_json_writer *writer, const char *key, const char *file)
{
    if (!file[0]) return;
    x70_json_text(writer, ",");
    x70_json_quote(writer, key, 32);
    x70_json_text(writer, ":");
    x70_json_quote(writer, file, ROLL_FILE);
}

static int encode(struct x70_json_writer *writer)
{
    int i;
    x70_json_text(writer, "{\"roll\":");
    x70_json_int(writer, disposable.size);
    if (disposable.slot) put_int(writer, "recipe", disposable.slot);
    put_int(writer, "left", disposable.left);
    put_file(writer, "look", disposable.look);
    put_file(writer, "was", disposable.was);
    if (disposable.was_slot) put_int(writer, "was_slot", disposable.was_slot);
    if (disposable.diptych) put_int(writer, "diptych", disposable.diptych);
    if (disposable.paused && disposable.left) put_int(writer, "paused", 1);
    if (disposable.unwound && disposable.left) put_int(writer, "unwound", 1);
    if (restore_due) {
        put_int(writer, "restore", 1);
        put_file(writer, "ended_look", ended_look);
        if (ended_slot) put_int(writer, "ended_slot", ended_slot);
    }
    for (i = 0; i < ROLL_OPTIONS; ++i)
        if (disposable.options[i] || i == ROLL_SCREEN) put_int(writer, fields[F_OPTIONS + i], disposable.options[i]);
    if (pre_text[0]) {
        x70_json_text(writer, ",\"pre_roll\":");
        x70_json_quote(writer, pre_text, PRE_ROLL_TEXT);
    }
    x70_json_text(writer, "}");
    return writer->error ? -22 : 0;
}

FM_NATIVE_SETTINGS_SECTION(disposable_settings, WHEN_READY, "disposable", decode, encode,
                           buffer, sizeof buffer, 0);
