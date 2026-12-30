#include "date_time_editor.h"

enum {
    FIELD_FIRST_DATE, FIELD_SECOND_DATE, FIELD_THIRD_DATE,
    FIELD_HOUR, FIELD_MINUTE, FIELD_FORMAT, FIELD_AM_PM, FIELD_COUNT,
};
/* The place of field `field` on the page: the date format stands before the date or after the time. */
static unsigned int at(unsigned int field)
{
    if (!Focalized_dateTimeClock.format_first || field > FIELD_FORMAT) return field;
    return field == FIELD_FORMAT ? 0 : field + 1u;
}
/* The field at place `place`. */
static unsigned int field_at(unsigned int place)
{
    if (!Focalized_dateTimeClock.format_first || place > FIELD_FORMAT) return place;
    return place ? place - 1u : FIELD_FORMAT;
}

/* The last field: AM, PM, and 24 hours on a body that has the choice. */
enum { CLOCK_AM, CLOCK_PM, CLOCK_24 };
enum { PART_YEAR, PART_MONTH, PART_DAY, PARTS };
enum { YEAR_MIN = 2000, YEAR_MAX = 2050, SEPARATOR_BYTES = 2, LABEL_BYTES = 16 };

/* The format the staged fields show: stepped in the format field, read again on each open. */
static int staged_format;
/* The clock the staged hour is written in (CLOCK_AM and CLOCK_PM count alike). */
static int staged_clock;

/* The hour of the day of hour field `hour` on clock `clock`, and back. */
static int hour_of_day(int hour, int clock) { return clock == CLOCK_24 ? hour : hour % 12 + (clock == CLOCK_PM) * 12; }
static int hour_shown(int hour, int clock) { return clock == CLOCK_24 ? hour : hour % 12 ? hour % 12 : 12; }

static int is_letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* The date part shown first, from the caption's first letter; the order is that part, then the
 * month and day (or year) as stock's formats arrange them. */
static void order_of(int format, unsigned char part_at[PARTS])
{
    char label[LABEL_BYTES];
    char first = 'Y';
    if (Focalized_dateTimeClock.format_label(format, label, sizeof label)) first = label[0];
    if (first == 'M' || first == 'm') {
        part_at[0] = PART_MONTH; part_at[1] = PART_DAY; part_at[2] = PART_YEAR;
    } else if (first == 'D' || first == 'd') {
        part_at[0] = PART_DAY; part_at[1] = PART_MONTH; part_at[2] = PART_YEAR;
    } else {
        part_at[0] = PART_YEAR; part_at[1] = PART_MONTH; part_at[2] = PART_DAY;
    }
}

static unsigned int field_of(int format, unsigned int part)
{
    unsigned char part_at[PARTS];
    unsigned int field;
    order_of(format, part_at);
    for (field = 0; field < PARTS; ++field)
        if (part_at[field] == part) return field;
    return 0;
}

static unsigned int part_of(int format, unsigned int field)
{
    unsigned char part_at[PARTS];
    order_of(format, part_at);
    return part_at[field < PARTS ? field : 0];
}

static const char *separator(unsigned int field)
{
    static char text[SEPARATOR_BYTES];
    char label[LABEL_BYTES];
    unsigned int index;
    field = field_at(field);
    if (field >= FIELD_THIRD_DATE) return field == FIELD_HOUR ? ":" : 0;
    text[0] = '.';
    text[1] = 0;
    if (Focalized_dateTimeClock.format_label(staged_format, label, sizeof label))
        for (index = 0; label[index]; ++index)
            if (!is_letter(label[index])) {
                text[0] = label[index];
                break;
            }
    return text;
}

static int leap_year(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

static int days_in_month(int year, int month)
{
    static const unsigned char days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 31;
    return month == 2 && leap_year(year) ? 29 : days[month - 1];
}

static int clamp_format(int key)
{
    unsigned int count = Focalized_dateTimeClock.format_count;
    if (key < 0) return 0;
    return count && (unsigned int)key >= count ? (int)count - 1 : key;
}

static void read(int values[FOCAL_EDITOR_FIELDS])
{
    struct Focalized_DateTime now = {0};
    staged_format = clamp_format(Focalized_dateTimeClock.format_get());
    Focalized_dateTimeClock.read(&now);
    staged_clock = Focalized_dateTimeClock.hours_24_get && Focalized_dateTimeClock.hours_24_get() ? CLOCK_24 :
        now.hour >= 12u ? CLOCK_PM : CLOCK_AM;
    values[at(field_of(staged_format, PART_YEAR))] = now.year;
    values[at(field_of(staged_format, PART_MONTH))] = now.month;
    values[at(field_of(staged_format, PART_DAY))] = now.day;
    values[at(FIELD_HOUR)] = hour_shown(now.hour, staged_clock);
    values[at(FIELD_MINUTE)] = now.minute;
    values[at(FIELD_FORMAT)] = staged_format;
    values[at(FIELD_AM_PM)] = staged_clock;
}

static void range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS], int *minimum,
                  int *maximum)
{
    int year = values[at(field_of(staged_format, PART_YEAR))];
    int month = values[at(field_of(staged_format, PART_MONTH))];
    field = field_at(field);
    if (field < FIELD_HOUR) {
        switch (part_of(staged_format, field)) {
        case PART_YEAR: *minimum = YEAR_MIN; *maximum = YEAR_MAX; break;
        case PART_MONTH: *minimum = 1; *maximum = 12; break;
        default: *minimum = 1; *maximum = days_in_month(year, month); break;
        }
        return;
    }
    switch (field) {
    case FIELD_HOUR:
        *minimum = staged_clock != CLOCK_24;
        *maximum = staged_clock == CLOCK_24 ? 23 : 12;
        break;
    case FIELD_MINUTE: *minimum = 0; *maximum = 59; break;
    case FIELD_FORMAT:
        *minimum = 0;
        *maximum = Focalized_dateTimeClock.format_count ?
                   (int)Focalized_dateTimeClock.format_count - 1 : 0;
        break;
    default:
        *minimum = CLOCK_AM;
        *maximum = Focalized_dateTimeClock.hours_24_get ? CLOCK_24 : CLOCK_PM;
        break;
    }
}

static void format(unsigned int field, int value, char *out, unsigned int capacity)
{
    unsigned int width = 2, length = 0, index;
    char reverse[4];
    if (!capacity) return;
    field = field_at(field);
    if (field == FIELD_FORMAT || field == FIELD_AM_PM) {
        const char *text = field == FIELD_AM_PM ? (value == CLOCK_24 ? "24H" : value ? "PM" : "AM") : 0;
        if (field == FIELD_FORMAT) {
            if (!Focalized_dateTimeClock.format_label(clamp_format(value), out, capacity)) out[0] = 0;
            return;
        }
        for (index = 0; index + 1 < capacity && text[index]; ++index) out[index] = text[index];
        out[index] = 0;
        return;
    }
    if (field < FIELD_HOUR && part_of(staged_format, field) == PART_YEAR) width = 4;
    do {
        reverse[length++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && length < sizeof reverse);
    while (length < width) reverse[length++] = '0';
    for (index = 0; index < width && index + 1 < capacity; ++index)
        out[index] = reverse[width - index - 1];
    out[index] = 0;
}

/* A new date format reorders the staged date parts before OK, as stock's does; a new clock writes the same
 * hour its own way, leaving 24 hours for the half of the day the hour is in. */
static void stepped(unsigned int field, int values[FOCAL_EDITOR_FIELDS])
{
    int before = staged_format, after;
    int parts[PARTS];
    unsigned int part;
    field = field_at(field);
    if (field == FIELD_AM_PM) {
        const int hour = hour_of_day(values[at(FIELD_HOUR)], staged_clock);
        if (staged_clock == CLOCK_24) values[at(FIELD_AM_PM)] = hour >= 12 ? CLOCK_PM : CLOCK_AM;
        staged_clock = values[at(FIELD_AM_PM)];
        values[at(FIELD_HOUR)] = hour_shown(hour, staged_clock);
        return;
    }
    if (field != FIELD_FORMAT) return;
    after = clamp_format(values[at(FIELD_FORMAT)]);
    if (after == before) return;
    for (part = 0; part < PARTS; ++part) parts[part] = values[at(field_of(before, part))];
    staged_format = after;
    for (part = 0; part < PARTS; ++part) values[at(field_of(after, part))] = parts[part];
}

static void apply(const int values[FOCAL_EDITOR_FIELDS])
{
    struct Focalized_DateTime then;
    then.year = (unsigned short)values[at(field_of(staged_format, PART_YEAR))];
    then.month = (unsigned char)values[at(field_of(staged_format, PART_MONTH))];
    then.day = (unsigned char)values[at(field_of(staged_format, PART_DAY))];
    then.hour = (unsigned char)hour_of_day(values[at(FIELD_HOUR)], values[at(FIELD_AM_PM)]);
    then.minute = (unsigned char)values[at(FIELD_MINUTE)];
    if (values[at(FIELD_FORMAT)] != Focalized_dateTimeClock.format_get())
        Focalized_dateTimeClock.format_set(values[at(FIELD_FORMAT)]);
    if (Focalized_dateTimeClock.hours_24_set &&
        (values[at(FIELD_AM_PM)] == CLOCK_24) != Focalized_dateTimeClock.hours_24_get())
        Focalized_dateTimeClock.hours_24_set(values[at(FIELD_AM_PM)] == CLOCK_24);
    Focalized_dateTimeClock.write(&then);
}

const struct Focal_Editor Focalized_Editor_dateTime = {
    .field_count = FIELD_COUNT,
    .line_index = {0, 0, 0, 0, 0, 1, 1},
    .group_index = {0, 0, 0, 1, 1, 2, 2},
    .separator = separator,
    .read = read,
    .range = range,
    .format = format,
    .apply = apply,
    .stepped = stepped,
};
