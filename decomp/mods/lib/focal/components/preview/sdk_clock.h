#ifndef FOCAL_SDK_CLOCK_H
#define FOCAL_SDK_CLOCK_H

#include "sdk_preview.h"
#include <stdio.h>

static int preview_clock_time[] = {14, 35};

static void preview_clock_read(int *values)
{
    values[0] = preview_clock_time[0];
    values[1] = preview_clock_time[1];
}

static void preview_clock_range(unsigned int field, const int *values, int *minimum, int *maximum)
{
    (void)values;
    *minimum = 0;
    *maximum = field ? 59 : 23;
}

static void preview_clock_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    (void)field;
    snprintf(out, capacity, "%02d", value);
}

static void preview_clock_apply(const int *values)
{
    preview_clock_time[0] = values[0];
    preview_clock_time[1] = values[1];
}

static const char *preview_clock_separator(unsigned int field)
{
    return field == 0 ? ":" : 0;
}

static const struct Focal_FooterHint preview_clock_hints[] = {
    {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
    {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL"},
};

static const struct Focal_Editor preview_clock = {
    .title = SDK_PREVIEW_CLOCK_TITLE, .field_count = 2, .separator = preview_clock_separator,
    .footer_hints = preview_clock_hints, .footer_hint_count = 2,
    .read = preview_clock_read, .range = preview_clock_range,
    .format = preview_clock_format, .apply = preview_clock_apply,
};

#endif
