#include "../../targets/xt20-211.h"
#include "xpp/editor_math.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void rollover(void)
{
    int year = 2026, month = 12, day = 31, hour = 23, minute = 30;
    xpp_focal_editor_add_minutes(&year, &month, &day, &hour, &minute, 60);
    assert(year == 2027 && month == 1 && day == 1 && hour == 0 && minute == 30);

    year = 2026; month = 1; day = 1; hour = 0; minute = 30;
    xpp_focal_editor_add_minutes(&year, &month, &day, &hour, &minute, -60);
    assert(year == 2025 && month == 12 && day == 31 && hour == 23 && minute == 30);

    year = 2024; month = 2; day = 28; hour = 23; minute = 30;
    xpp_focal_editor_add_minutes(&year, &month, &day, &hour, &minute, 60);
    assert(year == 2024 && month == 2 && day == 29 && hour == 0 && minute == 30);

    year = 2023; month = 2; day = 28; hour = 23; minute = 30;
    xpp_focal_editor_add_minutes(&year, &month, &day, &hour, &minute, 60);
    assert(year == 2023 && month == 3 && day == 1 && hour == 0 && minute == 30);
}

static void slider(void)
{
    const float top = 48.0f, height = 264.0f, knob = 24.0f;
    unsigned int previous = 0, i;
    assert(xpp_focal_editor_slider_index(top, top, height, knob, 11) == 0);
    assert(xpp_focal_editor_slider_index(top + height, top, height, knob, 11) == 10);
    assert(xpp_focal_editor_slider_index(top + height * 0.5f, top, height, knob, 11) == 5);
    assert(xpp_focal_editor_slider_index(top - 100.0f, top, height, knob, 11) == 0);
    assert(xpp_focal_editor_slider_index(top + height + 100.0f, top, height, knob, 11) == 10);
    /* A drag reports a run of positions: the index never moves backwards and
     * ends on the last entry. */
    for (i = 0; i < 11u; ++i) {
        const unsigned int index = xpp_focal_editor_slider_index(
            top + height * (float)i / 10.0f, top, height, knob, 11);
        assert(index >= previous);
        previous = index;
    }
    assert(previous == 10);
}

static void routing(void)
{
    assert(xpp_focal_editor_section_value_row(XPP_FOCAL_EDITOR_ISO_TABLE));
    assert(xpp_focal_editor_section_value_row(XPP_FOCAL_EDITOR_TIME_SELECT_TABLE));
    assert(!xpp_focal_editor_section_value_row(287));
    assert(!xpp_focal_editor_section_value_row(XPP_FOCAL_EDITOR_INTERVAL_TABLE));
}

static void interval(void)
{
    int value[XPP_FOCAL_EDITOR_INTERVAL_FIELDS] = {0, 0, 0, 1};
    int minimum, maximum;
    xpp_focal_editor_interval_range(XPP_FOCAL_EDITOR_INTERVAL_HOUR, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 24);
    xpp_focal_editor_interval_range(XPP_FOCAL_EDITOR_INTERVAL_MINUTE, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 59);
    /* Stock never allows 0:00:00: with no hours or minutes, seconds start at 1. */
    xpp_focal_editor_interval_range(XPP_FOCAL_EDITOR_INTERVAL_SECOND, value, &minimum, &maximum);
    assert(minimum == 1 && maximum == 59);
    value[0] = 24;
    xpp_focal_editor_interval_range(XPP_FOCAL_EDITOR_INTERVAL_MINUTE, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 0);
    xpp_focal_editor_interval_range(XPP_FOCAL_EDITOR_INTERVAL_SECOND, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 0);
    xpp_focal_editor_interval_range(XPP_FOCAL_EDITOR_INTERVAL_TIMES, value, &minimum, &maximum);
    /* xt20-211.h (included above) defines the infinity row: editor value
     * 1000 sits after 999, stored 0 reads back as 1000 and applies as 0. */
    assert(minimum == 1 && maximum == 1000);
    assert(xpp_focal_editor_interval_times_read(0) == 1000);
    assert(xpp_focal_editor_interval_times_read(999) == 999);
    assert(xpp_focal_editor_interval_times_read(1) == 1);
    assert(xpp_focal_editor_interval_times_apply(1000) == 0);
    assert(xpp_focal_editor_interval_times_apply(999) == 999);
    assert(xpp_focal_editor_interval_times_apply(1) == 1);
}

static void focal_length(void)
{
    int value[XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS] = {0, 5, 0};
    int minimum, maximum;
    for (unsigned field = 0; field < XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS; ++field) {
        xpp_focal_editor_focal_length_range(field, value, &minimum, &maximum);
        assert(minimum == 0 && maximum == 9);
    }
    value[1] = 0;
    xpp_focal_editor_focal_length_range(2, value, &minimum, &maximum);
    assert(minimum == 1 && maximum == 9);
    xpp_focal_editor_focal_length_range(1, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 9);
}

static void time_difference(void)
{
    int value[XPP_FOCAL_EDITOR_TIME_FIELDS] = {0, 0, 0};
    int minimum, maximum;
    xpp_focal_editor_time_range(XPP_FOCAL_EDITOR_TIME_SIGN, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 1);
    xpp_focal_editor_time_range(XPP_FOCAL_EDITOR_TIME_HOUR, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 23);
    xpp_focal_editor_time_range(XPP_FOCAL_EDITOR_TIME_MINUTE, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 3);
}

static void datetime(void)
{
    int value[XPP_FOCAL_EDITOR_DATETIME_FIELDS] = {2026, 10, 29, 2, 20, 0, 0};
    int minimum, maximum;
    assert(xpp_focal_editor_datetime_order_from_key(0) == 0);
    assert(xpp_focal_editor_datetime_order_from_key(1) == 2);
    assert(xpp_focal_editor_datetime_order_from_key(2) == 1);
    assert(xpp_focal_editor_datetime_key(0) == 0);
    assert(xpp_focal_editor_datetime_key(1) == 2);
    assert(xpp_focal_editor_datetime_key(2) == 1);

    xpp_focal_editor_datetime_clamp(value);
    assert(value[0] == 2026 && value[1] == 10 && value[2] == 29 &&
           value[3] == 2 && value[4] == 20 && value[5] == 0 && value[6] == 0);

    /* The stored order names the fields the date parts move between. */
    assert(xpp_focal_editor_datetime_field(0, XPP_FOCAL_EDITOR_DATE_MONTH) ==
           XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE);
    assert(xpp_focal_editor_datetime_field(1, XPP_FOCAL_EDITOR_DATE_MONTH) ==
           XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE);
    assert(xpp_focal_editor_datetime_field(2, XPP_FOCAL_EDITOR_DATE_YEAR) ==
           XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE);
    xpp_focal_editor_datetime_reorder(value, 0, 1);
    assert(value[0] == 10 && value[1] == 29 && value[2] == 2026);
    xpp_focal_editor_datetime_reorder(value, 1, 2);
    assert(value[0] == 29 && value[1] == 10 && value[2] == 2026);

    /* Day clamps to the month, including leap years. */
    value[0] = 2026;
    value[1] = 2;
    value[2] = 31;
    xpp_focal_editor_datetime_clamp(value);
    assert(value[2] == 28);
    value[0] = 2024;
    value[2] = 31;
    xpp_focal_editor_datetime_clamp(value);
    assert(value[2] == 29);
    value[0] = 2023;
    xpp_focal_editor_datetime_clamp(value);
    assert(value[1] == 2 && value[2] == 28);

    /* Stock's field ranges. */
    value[0] = 2026; value[1] = 10; value[2] = 29; value[6] = 0;
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE, value, &minimum, &maximum);
    assert(minimum == 2000 && maximum == 2050);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE, value, &minimum, &maximum);
    assert(minimum == 1 && maximum == 12);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE, value, &minimum, &maximum);
    assert(minimum == 1 && maximum == 31);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_HOUR, value, &minimum, &maximum);
    assert(minimum == 1 && maximum == 12);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_MINUTE, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 59);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_AM_PM, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 1);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_FORMAT, value, &minimum, &maximum);
    assert(minimum == 0 && maximum == 2);
    value[6] = 2; /* DD.MM.YYYY: the day is the first field, the year the third. */
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE, value, &minimum, &maximum);
    assert(minimum == 1 && maximum == 31);
    xpp_focal_editor_datetime_range(XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE, value, &minimum, &maximum);
    assert(minimum == 2000 && maximum == 2050);
}

int main(void)
{
    rollover();
    slider();
    routing();
    interval();
    focal_length();
    time_difference();
    datetime();
    puts("w4a editor checks passed");
    return 0;
}
