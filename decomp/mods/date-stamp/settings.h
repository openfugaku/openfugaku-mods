#ifndef FM_DATE_STAMP_SETTINGS_H
#define FM_DATE_STAMP_SETTINGS_H

#include "stamp.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json_choices.h"

/* The native files use different spellings for the same four format indices. */
static const char *const stored_on[] = {"off", "on"};
static const char *const stored_style[STAMP_STYLES] = {"orange", "white", "yellow"};
static const char *const stored_format[STAMP_FORMATS] = {
#ifdef A7_CARD_TARGET
    "year-month-day", "day-month-year", "month-day-year", "time"
#else
    "year_month_day", "day_month_year", "month_day_year", "time"
#endif
};
static const char *const stored_corner[STAMP_CORNERS] = {"right", "left"};

static const struct FM_JsonChoice stamp_fields[] = {
    {"on", stored_on, 2, 0, NULL},
    {"style", stored_style, STAMP_STYLES, STAMP_ORANGE_LED, NULL},
    {"format", stored_format, STAMP_FORMATS, STAMP_YMD, NULL},
    {"corner", stored_corner, STAMP_CORNERS, STAMP_RIGHT, NULL},
};
enum { STAMP_FIELDS = sizeof stamp_fields / sizeof stamp_fields[0], STAMP_TOKENS = 1 + 2 * STAMP_FIELDS };

static inline void date_stamp_snapshot(int *values)
{
    values[0] = date_stamp_on;
    values[1] = date_stamp_style;
    values[2] = date_stamp_format;
    values[3] = date_stamp_corner;
}

/* Preserve the native publication order. A7 enables the stamp last. */
static inline void date_stamp_publish(const int *values)
{
#ifndef A7_CARD_TARGET
    date_stamp_on = values[0];
#endif
    date_stamp_style = values[1];
    date_stamp_format = values[2];
    date_stamp_corner = values[3];
#ifdef A7_CARD_TARGET
    date_stamp_on = values[0];
#endif
}

static int date_stamp_decode(const char *text, int length)
{
    jsmntok_t tokens[STAMP_TOKENS];
    struct x70_json json;
    int values[STAMP_FIELDS];
    if (x70_json_parse(&json, text, length, tokens, STAMP_TOKENS) ||
        FM_JsonReadChoices(&json, stamp_fields, STAMP_FIELDS, values))
        return -22;
    date_stamp_publish(values);
    return 1;
}

static int date_stamp_encode(struct x70_json_writer *writer)
{
    int values[STAMP_FIELDS];
    date_stamp_snapshot(values);
    return FM_JsonWriteChoices(writer, stamp_fields, STAMP_FIELDS, values);
}

static char settings_buffer[96];
FM_NATIVE_SETTINGS_SECTION(date_stamp_settings, WHEN_READY, "date-stamp",
                           date_stamp_decode, date_stamp_encode, settings_buffer, sizeof settings_buffer, 0);

#if !defined(A7_CARD_TARGET) || defined(XPP_RECIPES_FILES)
static int custom_current(int *values)
{
#ifdef XPP_RECIPES_FILES
    date_stamp_snapshot(values);
#else
    int current[STAMP_FIELDS], i;
    date_stamp_snapshot(current);
    for (i = 0; i < STAMP_FIELDS; ++i)
        if ((unsigned int)current[i] >= stamp_fields[i].count)
            return 0;
    for (i = 0; i < STAMP_FIELDS; ++i)
        values[i] = current[i];
#endif
    return 1;
}

static void custom_apply(const int *values, int persist)
{
    date_stamp_publish(values);
    if (persist)
        FM_NativeSettingsRequestSave(&date_stamp_settings, 0);
#ifndef XPP_RECIPES_FILES
    else
        FM_NativeSettingsPublish(&date_stamp_settings);
#endif
}
#endif
#endif
