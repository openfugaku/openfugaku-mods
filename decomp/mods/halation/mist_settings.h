#ifndef FM_MIST_SETTINGS_H
#define FM_MIST_SETTINGS_H

#include "fm_json_choices.h"
#include "x70_json.h"
#include "x70_mist.h"
#include "x70_settings.h"

/* The user's choices, as lib/mist numbers them. OFF keeps its type. */
FM_NATIVE_SETTINGS_SHARED volatile int mist_type = X70_MIST_BLACK;
FM_NATIVE_SETTINGS_SHARED volatile int mist_grade = X70_MIST_OFF;

static const char *const stored_types[X70_MIST_TYPES] = {"black", "white", "warm"};
static const char *const stored_grades[X70_MIST_GRADES] = {"off", "1/8", "1/4", "1/2", "1"};

static const struct FM_JsonChoice mist_fields[] = {
    {"type", stored_types, X70_MIST_TYPES, X70_MIST_BLACK, 0},
    {"grade", stored_grades, X70_MIST_GRADES, X70_MIST_OFF, 0},
};
enum { MIST_FIELDS = sizeof mist_fields / sizeof mist_fields[0], MIST_TOKENS = 1 + 2 * MIST_FIELDS };

/* After every change of the choices, from any task. */
static void mist_chosen(void);

static int mist_decode(const char *text, int length)
{
    jsmntok_t tokens[MIST_TOKENS];
    struct x70_json json;
    int values[MIST_FIELDS];
    if (x70_json_parse(&json, text, length, tokens, MIST_TOKENS) ||
        FM_JsonReadChoices(&json, mist_fields, MIST_FIELDS, values))
        return -22;
    mist_type = values[0];
    mist_grade = values[1];
    mist_chosen();
    return 1;
}

static int mist_encode(struct x70_json_writer *w)
{
    const int values[] = {mist_type, mist_grade};
    return FM_JsonWriteChoices(w, mist_fields, MIST_FIELDS, values);
}

static char settings_buffer[48];
FM_NATIVE_SETTINGS_SECTION(mist_settings, WHEN_READY, "mist",
                           mist_decode, mist_encode, settings_buffer, sizeof settings_buffer, 0);

#endif
