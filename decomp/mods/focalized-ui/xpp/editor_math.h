#ifndef XPP_FOCAL_EDITOR_MATH_H
#define XPP_FOCAL_EDITOR_MATH_H

/* The X-T20 editors' field rules, kept free of firmware calls so the host
 * checks can exercise the ranges, clamping and calendar rollover directly. */

enum {
    XPP_FOCAL_EDITOR_INTERVAL_HOUR,
    XPP_FOCAL_EDITOR_INTERVAL_MINUTE,
    XPP_FOCAL_EDITOR_INTERVAL_SECOND,
    XPP_FOCAL_EDITOR_INTERVAL_TIMES,
    XPP_FOCAL_EDITOR_INTERVAL_FIELDS
};

enum {
    XPP_FOCAL_EDITOR_TIME_SIGN,
    XPP_FOCAL_EDITOR_TIME_HOUR,
    XPP_FOCAL_EDITOR_TIME_MINUTE,
    XPP_FOCAL_EDITOR_TIME_FIELDS
};

/* DATE/TIME: the stock editor's seven fields, the three date parts in the
 * format's display order, hour (12-hour), minute and AM/PM on one line and
 * the date format on the next, as the X70 editor does. */
enum {
    XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE,
    XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE,
    XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE,
    XPP_FOCAL_EDITOR_DATETIME_HOUR,
    XPP_FOCAL_EDITOR_DATETIME_MINUTE,
    XPP_FOCAL_EDITOR_DATETIME_AM_PM,
    XPP_FOCAL_EDITOR_DATETIME_FORMAT,
    XPP_FOCAL_EDITOR_DATETIME_FIELDS
};

enum {
    XPP_FOCAL_EDITOR_DATE_YEAR,
    XPP_FOCAL_EDITOR_DATE_MONTH,
    XPP_FOCAL_EDITOR_DATE_DAY
};

static inline int xpp_focal_editor_days_in_month(int year, int month)
{
    static const unsigned char days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 31;
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) return 29;
    return days[month - 1];
}

static inline void xpp_focal_editor_interval_range(unsigned field,
                                              const int value[XPP_FOCAL_EDITOR_INTERVAL_FIELDS],
                                              int *minimum, int *maximum)
{
    switch (field) {
    case XPP_FOCAL_EDITOR_INTERVAL_HOUR:
        *minimum = 0;
        *maximum = 24;
        break;
    case XPP_FOCAL_EDITOR_INTERVAL_MINUTE:
        *minimum = 0;
        *maximum = value[0] == 24 ? 0 : 59;
        break;
    case XPP_FOCAL_EDITOR_INTERVAL_SECOND:
        *minimum = value[0] == 0 && value[1] == 0 ? 1 : 0;
        *maximum = value[0] == 24 ? 0 : 59;
        break;
    default:
        *minimum = 1;
#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
        *maximum = 1000; /* editor value for the stock infinity row */
#else
        *maximum = 999;
#endif
        break;
    }
}

/* NUMBER OF TIMES editor value <-> stock stored value. On a body whose
 * stock list has an infinity row (XPP_FOCAL_INTERVAL_TIMES_INFINITY, e.g.
 * the X-T20: row key 0 stores 0), the editor shows 1000 for it, between
 * 001 and 999 when stepping down, exactly where stock puts it. */
static inline int xpp_focal_editor_interval_times_read(int stored)
{
#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
    if (stored == 0) return 1000;
#endif
    return stored;
}

static inline int xpp_focal_editor_interval_times_apply(int value)
{
#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
    if (value == 1000) return 0;
    if (value < 1) return 1;
    if (value > 999) return 999;
#endif
    return value;
}

/* A focal length's digits, hundreds first. 000 is no focal length: the units
 * start at 1 when the other digits are 0. */
enum { XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS = 3 };

static inline void xpp_focal_editor_focal_length_range(unsigned field,
                                          const int value[XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS],
                                          int *minimum, int *maximum)
{
    *minimum = field == 2 && value[0] == 0 && value[1] == 0 ? 1 : 0;
    *maximum = 9;
}

static inline void xpp_focal_editor_time_range(unsigned field,
                                          const int value[XPP_FOCAL_EDITOR_TIME_FIELDS],
                                          int *minimum, int *maximum)
{
    (void)value;
    *minimum = 0;
    switch (field) {
    case XPP_FOCAL_EDITOR_TIME_SIGN:
        *maximum = 1;
        break;
    case XPP_FOCAL_EDITOR_TIME_HOUR:
        *maximum = 23;
        break;
    default:
        *maximum = 3; /* 15-minute quarters */
        break;
    }
}

/* ---- DATE/TIME ---------------------------------------------------------
 *
 * The stored format value is the one stock's settings bank holds: 0 shows
 * year, month, day; 1 shows month, day, year; 2 shows day, month, year. The
 * date fields are kept in display order, as the X70 editor keeps them, so a
 * format change moves the values to their new fields. */
static inline int xpp_focal_editor_datetime_order(int format)
{
    if (format < 0) return 0;
    if (format > 2) return 2;
    return format;
}

/* Stock's DATE FORMAT menu value is the table row key (0 YYYY.MM.DD,
 * 1 DD.MM.YYYY, 2 MM/DD/YYYY); the settings bank stores the X70 order
 * (0 Y/M/D, 1 M/D/Y, 2 D/M/Y). menu_setparam takes the row key,
 * ui_property_value returns it, and the bank holds the stored value. */
static inline int xpp_focal_editor_datetime_order_from_key(int key)
{
    static const int keys[] = XPP_FOCAL_DATE_ORDER_KEYS;
    for (unsigned int order = 0; order < sizeof keys / sizeof keys[0]; ++order)
        if (keys[order] == key) return (int)order;
    return 0;
}

static inline int xpp_focal_editor_datetime_key(int order)
{
    static const int keys[] = XPP_FOCAL_DATE_ORDER_KEYS;
    return keys[order == 1 || order == 2 ? order : 0];
}

/* Field index (1..3) of one date part for a format value. */
static inline unsigned int xpp_focal_editor_datetime_field(int order, unsigned int part)
{
    static const unsigned char field[3][3] = {
        {XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE,
         XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE,
         XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE},   /* YYYY.MM.DD */
        {XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE,
         XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE,
         XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE},  /* MM/DD/YYYY */
        {XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE,
         XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE,
         XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE},   /* DD.MM.YYYY */
    };
    return field[xpp_focal_editor_datetime_order(order)][part];
}

/* Which date part is shown in field index 1..3. */
static inline unsigned int xpp_focal_editor_datetime_part(int order, unsigned int index)
{
    unsigned int part;
    for (part = XPP_FOCAL_EDITOR_DATE_YEAR; part <= XPP_FOCAL_EDITOR_DATE_DAY; ++part)
        if (xpp_focal_editor_datetime_field(order, part) == index) return part;
    return XPP_FOCAL_EDITOR_DATE_DAY;
}

static inline void xpp_focal_editor_datetime_store(int value[XPP_FOCAL_EDITOR_DATETIME_FIELDS],
                                              int order, unsigned int part, int set)
{
    if (part == XPP_FOCAL_EDITOR_DATE_YEAR) {
        if (set < 2000) set = 2000;
        if (set > 2050) set = 2050;
    } else if (part == XPP_FOCAL_EDITOR_DATE_MONTH) {
        if (set < 1) set = 1;
        if (set > 12) set = 12;
    } else {
        int days = xpp_focal_editor_days_in_month(
            value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_YEAR)],
            value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_MONTH)]);
        if (set < 1) set = 1;
        if (set > days) set = days;
    }
    value[xpp_focal_editor_datetime_field(order, part)] = set;
}

static inline void xpp_focal_editor_datetime_clamp(int value[XPP_FOCAL_EDITOR_DATETIME_FIELDS])
{
    int order = xpp_focal_editor_datetime_order(value[XPP_FOCAL_EDITOR_DATETIME_FORMAT]);
    value[XPP_FOCAL_EDITOR_DATETIME_FORMAT] = order;
    xpp_focal_editor_datetime_store(value, order, XPP_FOCAL_EDITOR_DATE_YEAR,
        value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_YEAR)]);
    xpp_focal_editor_datetime_store(value, order, XPP_FOCAL_EDITOR_DATE_MONTH,
        value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_MONTH)]);
    xpp_focal_editor_datetime_store(value, order, XPP_FOCAL_EDITOR_DATE_DAY,
        value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_DAY)]);
    if (value[XPP_FOCAL_EDITOR_DATETIME_HOUR] < 1) value[XPP_FOCAL_EDITOR_DATETIME_HOUR] = 1;
    if (value[XPP_FOCAL_EDITOR_DATETIME_HOUR] > 12) value[XPP_FOCAL_EDITOR_DATETIME_HOUR] = 12;
    if (value[XPP_FOCAL_EDITOR_DATETIME_MINUTE] < 0) value[XPP_FOCAL_EDITOR_DATETIME_MINUTE] = 0;
    if (value[XPP_FOCAL_EDITOR_DATETIME_MINUTE] > 59) value[XPP_FOCAL_EDITOR_DATETIME_MINUTE] = 59;
    if (value[XPP_FOCAL_EDITOR_DATETIME_AM_PM] < 0) value[XPP_FOCAL_EDITOR_DATETIME_AM_PM] = 0;
    if (value[XPP_FOCAL_EDITOR_DATETIME_AM_PM] > 1) value[XPP_FOCAL_EDITOR_DATETIME_AM_PM] = 1;
}

static inline void xpp_focal_editor_datetime_range(unsigned field,
                                              const int value[XPP_FOCAL_EDITOR_DATETIME_FIELDS],
                                              int *minimum, int *maximum)
{
    int order = xpp_focal_editor_datetime_order(value[XPP_FOCAL_EDITOR_DATETIME_FORMAT]);
    if (field >= XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE && field <= XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE) {
        switch (xpp_focal_editor_datetime_part(order, field)) {
        case XPP_FOCAL_EDITOR_DATE_YEAR:
            *minimum = 2000;
            *maximum = 2050;
            return;
        case XPP_FOCAL_EDITOR_DATE_MONTH:
            *minimum = 1;
            *maximum = 12;
            return;
        default:
            *minimum = 1;
            *maximum = xpp_focal_editor_days_in_month(
                value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_YEAR)],
                value[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_MONTH)]);
            return;
        }
    }
    switch (field) {
    case XPP_FOCAL_EDITOR_DATETIME_FORMAT:
        *minimum = 0;
        *maximum = 2;
        break;
    case XPP_FOCAL_EDITOR_DATETIME_HOUR:
        *minimum = 1;
        *maximum = 12;
        break;
    case XPP_FOCAL_EDITOR_DATETIME_AM_PM:
        *minimum = 0;
        *maximum = 1;
        break;
    default:
        *minimum = 0;
        *maximum = 59;
        break;
    }
}

static inline void xpp_focal_editor_datetime_reorder(int value[XPP_FOCAL_EDITOR_DATETIME_FIELDS],
                                                int before, int after)
{
    int parts[3];
    unsigned int part;
    for (part = XPP_FOCAL_EDITOR_DATE_YEAR; part <= XPP_FOCAL_EDITOR_DATE_DAY; ++part)
        parts[part] = value[xpp_focal_editor_datetime_field(before, part)];
    for (part = XPP_FOCAL_EDITOR_DATE_YEAR; part <= XPP_FOCAL_EDITOR_DATE_DAY; ++part)
        value[xpp_focal_editor_datetime_field(after, part)] = parts[part];
}

/* Add a signed number of minutes to a local date and time, carrying days,
 * months and years. Years are full years; months are 1..12. */
static inline void xpp_focal_editor_add_minutes(int *year, int *month, int *day,
                                           int *hour, int *minute, int delta)
{
    int total, days;
    if (!year || !month || !day || !hour || !minute) return;
    total = *hour * 60 + *minute + delta;
    while (total < 0) {
        total += 24 * 60;
        if (--(*day) < 1) {
            if (--(*month) < 1) {
                *month = 12;
                --(*year);
            }
            *day = xpp_focal_editor_days_in_month(*year, *month);
        }
    }
    while (total >= 24 * 60) {
        total -= 24 * 60;
        days = xpp_focal_editor_days_in_month(*year, *month);
        if (++(*day) > days) {
            *day = 1;
            if (++(*month) > 12) {
                *month = 1;
                ++(*year);
            }
        }
    }
    *hour = total / 60;
    *minute = total % 60;
}

/* A tap or drag's position on the slider track, in row indexes. The track's
 * top is in the same layer coordinates as the gesture. */
static inline unsigned xpp_focal_editor_slider_index(float local_y, float top,
                                                float height, float knob,
                                                unsigned count)
{
    float span = height - knob;
    float y = local_y - top - knob * 0.5f;
    if (count < 2u || !(span > 0.0f)) return 0;
    if (y < 0.0f) y = 0.0f;
    if (y > span) y = span;
    return (unsigned)(y / span * (float)(count - 1u) + 0.5f);
}

/* Which section pages contain rows that set a value in place. Only these
 * pages may apply a childless row; other childless rows remain stock
 * actions. */
static inline int xpp_focal_editor_section_value_row(unsigned table_id)
{
    return table_id == XPP_FOCAL_EDITOR_ISO_TABLE ||
        table_id == XPP_FOCAL_EDITOR_TIME_SELECT_TABLE;
}

#endif
