#include "target_facts.generated.h"
#include "resources.h"
#include "rows_x70_110.h"
#include "focal_editor.h"
#include "drivers/display/avout_service.h"

enum {
    FOCALIZED_DATE_TIME_FIRST_DATE_FIELD,
    FOCALIZED_DATE_TIME_SECOND_DATE_FIELD,
    FOCALIZED_DATE_TIME_THIRD_DATE_FIELD,
    FOCALIZED_DATE_TIME_HOUR,
    FOCALIZED_DATE_TIME_MINUTE,
    FOCALIZED_DATE_TIME_DATE_FORMAT,
    FOCALIZED_DATE_TIME_AM_PM,
    FOCALIZED_DATE_TIME_FIELD_COUNT,
};

enum {
    FOCALIZED_DATE_TIME_YEAR,
    FOCALIZED_DATE_TIME_MONTH,
    FOCALIZED_DATE_TIME_DAY,
};

enum { FOCALIZED_DATE_TIME_YEAR_MIN = 2000, FOCALIZED_DATE_TIME_YEAR_MAX = 2050 };

static const struct Focal_FooterHint Focalized_dateTimeFooterHints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
};

extern int ui_setting_get_current_profile_value_forward(int setting_id,
                                                         int use_default);
extern void ui_setting_set_current_profile_value_forward(int setting_id,
                                                          int value,
                                                          int reserved);
extern unsigned int ui_allocate_event_token(unsigned int tag);
extern int avout_read_calendar(const struct avout_calendar_output *parameters);
extern int avout_write_calendar(const struct avout_calendar_input *parameters);

static int Focalized_dateTimeClampFormat(int value)
{
    if (value < 0) return 0;
    if (value > 2) return 2;
    return value;
}

static int Focalized_dateTimeOrder(void)
{
    return Focalized_dateTimeClampFormat(
        ui_setting_get_current_profile_value_forward(Focalized_dateTimeSettings_x70_110[FOCALIZED_DATE_ORDER], 0));
}

static const char *Focalized_dateTimeSeparator(unsigned int field)
{
    if (field < FOCALIZED_DATE_TIME_THIRD_DATE_FIELD)
        return Focalized_dateTimeOrder() == 1 ? "/" : ".";
    if (field == FOCALIZED_DATE_TIME_HOUR) return ":";
    return 0;
}

/* Each row maps a date part to its field index in stock's displayed order. */
static unsigned int Focalized_dateTimeDateField(int order, unsigned int part)
{
    static const unsigned char field_by_order[3][3] = {
        {FOCALIZED_DATE_TIME_FIRST_DATE_FIELD,
         FOCALIZED_DATE_TIME_SECOND_DATE_FIELD,
         FOCALIZED_DATE_TIME_THIRD_DATE_FIELD}, /* YYYY.MM.DD */
        {FOCALIZED_DATE_TIME_THIRD_DATE_FIELD,
         FOCALIZED_DATE_TIME_FIRST_DATE_FIELD,
         FOCALIZED_DATE_TIME_SECOND_DATE_FIELD}, /* MM/DD/YYYY */
        {FOCALIZED_DATE_TIME_THIRD_DATE_FIELD,
         FOCALIZED_DATE_TIME_SECOND_DATE_FIELD,
         FOCALIZED_DATE_TIME_FIRST_DATE_FIELD}, /* DD.MM.YYYY */
    };

    return field_by_order[Focalized_dateTimeClampFormat(order)][part];
}

static unsigned int Focalized_dateTimeDatePart(int order, unsigned int field)
{
    for (unsigned int part = FOCALIZED_DATE_TIME_YEAR;
         part <= FOCALIZED_DATE_TIME_DAY; ++part) {
        if (Focalized_dateTimeDateField(order, part) == field) return part;
    }
    return FOCALIZED_DATE_TIME_DAY;
}

static int Focalized_dateTimeLeapYear(int year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static int Focalized_dateTimeDaysInMonth(int year, int month)
{
    static const unsigned char days[] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31,
    };

    if (month == 2 && Focalized_dateTimeLeapYear(year)) return 29;
    return days[month - 1];
}

static void Focalized_dateTimeRead(int values[FOCAL_EDITOR_FIELDS])
{
    struct avout_date date = {0};
    struct avout_time time = {0};
    struct avout_calendar_output output = {&date, &time};
    unsigned int display_hour;
    int order = Focalized_dateTimeOrder();

    ui_setting_set_current_profile_value_forward(Focalized_dateTimeSettings_x70_110[FOCALIZED_DATE_ORDER], order, 0);
    (void)avout_read_calendar(&output);
    display_hour = time.hour % 12u;
    if (display_hour == 0) display_hour = 12;
    values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_YEAR)] = date.year;
    values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_MONTH)] = date.month;
    values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_DAY)] = date.day;
    values[FOCALIZED_DATE_TIME_HOUR] = (int)display_hour;
    values[FOCALIZED_DATE_TIME_MINUTE] = time.minute;
    values[FOCALIZED_DATE_TIME_DATE_FORMAT] = order;
    values[FOCALIZED_DATE_TIME_AM_PM] = time.hour >= 12u;
}

static void Focalized_dateTimeRange(unsigned int field,
                                  const int values[FOCAL_EDITOR_FIELDS],
                                  int *minimum, int *maximum)
{
    int order = Focalized_dateTimeOrder();
    int year = values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_YEAR)];
    int month = values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_MONTH)];

    if (field < FOCALIZED_DATE_TIME_HOUR) {
        switch (Focalized_dateTimeDatePart(order, field)) {
        case FOCALIZED_DATE_TIME_YEAR:
            *minimum = FOCALIZED_DATE_TIME_YEAR_MIN;
            *maximum = FOCALIZED_DATE_TIME_YEAR_MAX;
            break;
        case FOCALIZED_DATE_TIME_MONTH:
            *minimum = 1;
            *maximum = 12;
            break;
        case FOCALIZED_DATE_TIME_DAY:
            *minimum = 1;
            *maximum = Focalized_dateTimeDaysInMonth(year, month);
            break;
        }
        return;
    }

    switch (field) {
    case FOCALIZED_DATE_TIME_HOUR:
        *minimum = 1;
        *maximum = 12;
        break;
    case FOCALIZED_DATE_TIME_MINUTE:
        *minimum = 0;
        *maximum = 59;
        break;
    case FOCALIZED_DATE_TIME_DATE_FORMAT:
        *minimum = 0;
        *maximum = 2;
        break;
    case FOCALIZED_DATE_TIME_AM_PM:
        *minimum = 0;
        *maximum = 1;
        break;
    }
}

static void Focalized_dateTimeFormat(unsigned int field, int value, char *out,
                                   unsigned int capacity)
{
    static const char *const date_formats[] = {
        "YYYY.MM.DD", "MM/DD/YYYY", "DD.MM.YYYY",
    };
    unsigned int width = 0, length = 0, index;
    char reverse[4];
    const char *text = 0;

    if (capacity == 0) return;
    if (field < FOCALIZED_DATE_TIME_HOUR) {
        int order = Focalized_dateTimeOrder();
        unsigned int part = Focalized_dateTimeDatePart(order, field);
        width = part == FOCALIZED_DATE_TIME_YEAR ? 4 : 2;
    } else if (field == FOCALIZED_DATE_TIME_HOUR ||
               field == FOCALIZED_DATE_TIME_MINUTE) {
        width = 2;
    } else if (field == FOCALIZED_DATE_TIME_DATE_FORMAT) {
        text = date_formats[Focalized_dateTimeClampFormat(value)];
    } else {
        text = value ? "PM" : "AM";
    }

    if (text) {
        for (index = 0; index + 1 < capacity && text[index]; ++index)
            out[index] = text[index];
        out[index] = '\0';
        return;
    }

    do {
        reverse[length++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && length < sizeof reverse);
    while (length < width) reverse[length++] = '0';
    for (index = 0; index < width && index + 1 < capacity; ++index)
        out[index] = reverse[width - index - 1];
    out[index] = '\0';
}

static void Focalized_dateTimeApply(const int values[FOCAL_EDITOR_FIELDS])
{
    struct avout_date date;
    struct avout_time time = {0};
    struct avout_calendar_input input;
    int order = Focalized_dateTimeOrder();
    int year = values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_YEAR)];
    int month = values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_MONTH)];
    int day = values[Focalized_dateTimeDateField(order, FOCALIZED_DATE_TIME_DAY)];
    int hour = values[FOCALIZED_DATE_TIME_HOUR];
    int minute = values[FOCALIZED_DATE_TIME_MINUTE];
    int am_pm = values[FOCALIZED_DATE_TIME_AM_PM];

    date.year = (unsigned short)year;
    date.month = (unsigned char)month;
    date.day = (unsigned char)day;
    time.hour = (unsigned char)(hour % 12 + am_pm * 12);
    time.minute = (unsigned char)minute;
    if (values[FOCALIZED_DATE_TIME_DATE_FORMAT] != order)
        ui_setting_set_current_profile_value_forward(
            Focalized_dateTimeSettings_x70_110[FOCALIZED_DATE_ORDER], values[FOCALIZED_DATE_TIME_DATE_FORMAT], 0);
    ui_setting_set_current_profile_value_forward(Focalized_dateTimeSettings_x70_110[FOCALIZED_DATE_CLOCK_SET], 1, 0);
    input.date = &date;
    input.time = &time;
    input.mode = (unsigned short)ui_allocate_event_token(FOCALIZED_CALENDAR_EVENT_TAG);
    (void)avout_write_calendar(&input);
}

/* Stock overlay_draw_date_editor (0x019e795c) uses profile setting 0x41 to
 * order the date fields and selects the date-format option at field 5.
 * date_editor_selected_number sets
 * the year limits to 2000..2050. The overlay displays a 12-hour clock with
 * AM/PM and applies through AVOUT (0x010de040 / 0x010de190), using event tag
 * 0x01030000. */
/* Like stock, a new DATE FORMAT is written at once and the date fields
 * reorder before OK: move each staged part to its place in the new order. */
static void Focalized_dateTimeStepped(unsigned int field, int values[FOCAL_EDITOR_FIELDS])
{
    int before = Focalized_dateTimeOrder(), after;
    int parts[FOCALIZED_DATE_TIME_DAY + 1];
    unsigned int part;
    if (field != FOCALIZED_DATE_TIME_DATE_FORMAT) return;
    after = Focalized_dateTimeClampFormat(values[FOCALIZED_DATE_TIME_DATE_FORMAT]);
    if (after == before) return;
    for (part = FOCALIZED_DATE_TIME_YEAR; part <= FOCALIZED_DATE_TIME_DAY; ++part)
        parts[part] = values[Focalized_dateTimeDateField(before, part)];
    for (part = FOCALIZED_DATE_TIME_YEAR; part <= FOCALIZED_DATE_TIME_DAY; ++part)
        values[Focalized_dateTimeDateField(after, part)] = parts[part];
    ui_setting_set_current_profile_value_forward(Focalized_dateTimeSettings_x70_110[FOCALIZED_DATE_ORDER], after, 0);
}

const struct Focal_Editor Focalized_Editor_dateTime_x70_110 = {
    .title = FOCALIZED_RESOURCE_DATE_TIME_TITLE,
    .footer_hints = Focalized_dateTimeFooterHints,
    .footer_hint_count = sizeof Focalized_dateTimeFooterHints /
        sizeof Focalized_dateTimeFooterHints[0],
    .field_count = FOCALIZED_DATE_TIME_FIELD_COUNT,
    .line_index = {0, 0, 0, 0, 0, 1, 1},
    .group_index = {0, 0, 0, 1, 1, 2, 2},
    .separator = Focalized_dateTimeSeparator,
    .read = Focalized_dateTimeRead,
    .range = Focalized_dateTimeRange,
    .format = Focalized_dateTimeFormat,
    .apply = Focalized_dateTimeApply,
    .stepped = Focalized_dateTimeStepped,
    .accept_on_playback = 1,
};
