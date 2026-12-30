/* The X-T20 value editors, presented with the X70's value editor component:
 * DATE/TIME, TIME DIFFERENCE and INTERVAL TIMER. Each descriptor reads stock's
 * current values, formats its fields and applies them through the stock setter
 * the Wave 4A/4B editors used. The component (lib/focal ValueEditor.c via
 * Focal_ListEditor) owns the side-by-side fields, wheel arrows, focus bar,
 * auxiliary rows and footer. */
#include "focal_components.h"
#include "editor_math.h"
#include "xpp_focal_body.h"
#include <string.h>

extern __attribute__((long_call)) unsigned long long ui_property_value(unsigned int property);
/* The stock setter wrapper of menu_model.c (menu_setparam + dispatch,
 * after the dependency checks). */
extern int FM_XppFocal_applyValue(unsigned int property, unsigned int key);

/* Section headings the X-T20 stock screen uses (INTERVAL / NUMBER OF TIMES).
 * They are X-T20 literals, not X70 catalog ids; root.c's caption hook
 * answers them. */
enum {
    XPP_FOCAL_EDITOR_HEADING_INTERVAL = 2147483649u,
    XPP_FOCAL_EDITOR_HEADING_COUNT,
    XPP_FOCAL_EDITOR_HEADING_DATETIME,
    XPP_FOCAL_EDITOR_HEADING_TIME,
    XPP_FOCAL_EDITOR_HEADING_FOCAL_LENGTH,
};

const char *FM_XppFocal_editorCaption(unsigned int resource)
{
    if (resource == XPP_FOCAL_EDITOR_HEADING_INTERVAL) return "INTERVAL";
    if (resource == XPP_FOCAL_EDITOR_HEADING_COUNT) return "NUMBER OF TIMES";
    if (resource == XPP_FOCAL_EDITOR_HEADING_DATETIME) return "DATE/TIME";
    if (resource == XPP_FOCAL_EDITOR_HEADING_TIME) return "TIME DIFFERENCE";
    if (resource == XPP_FOCAL_EDITOR_HEADING_FOCAL_LENGTH) return "FOCAL LENGTH SETTING";
    return 0;
}

static void copy_text(char *out, unsigned int capacity, const char *text)
{
    unsigned int used = 0;
    if (!capacity) return;
    while (text && text[used] && used + 1u < capacity) {
        out[used] = text[used];
        ++used;
    }
    out[used] = '\0';
}

static void number_text(unsigned int value, unsigned int digits, char *out,
                        unsigned int capacity)
{
    char reverse[10];
    unsigned int count = 0, used = 0;
    if (!capacity) return;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof reverse);
    while (count < digits && count < sizeof reverse) reverse[count++] = '0';
    while (count && used + 1u < capacity) out[used++] = reverse[--count];
    out[used] = '\0';
}

/* A date and 12-hour time in the stored date order, as stock's TIME
 * DIFFERENCE rows show them. */
static void stamp_text(int order, int year, int month, int day, int hour,
                       int minute, char *out, unsigned int capacity)
{
    unsigned int used = 0, hour12 = (unsigned int)hour % 12u;
    char part[8];
    if (!capacity) return;
    out[0] = '\0';
    if (!hour12) hour12 = 12;
#define APPEND(text) do { \
        const char *append_text = (text); \
        while (*append_text && used + 1u < capacity) out[used++] = *append_text++; \
        out[used] = '\0'; \
    } while (0)
    if (order == 1) {
        number_text((unsigned int)month, 2, part, sizeof part); APPEND(part);
        APPEND("/");
        number_text((unsigned int)day, 2, part, sizeof part); APPEND(part);
        APPEND("/");
        number_text((unsigned int)year, 4, part, sizeof part); APPEND(part);
    } else {
        number_text((unsigned int)year, 4, part, sizeof part); APPEND(part);
        APPEND(".");
        number_text((unsigned int)month, 2, part, sizeof part); APPEND(part);
        APPEND(".");
        number_text((unsigned int)day, 2, part, sizeof part); APPEND(part);
    }
    number_text(hour12, hour12 >= 10u ? 2u : 1u, part, sizeof part);
    APPEND(" ");
    APPEND(part);
    APPEND(":");
    number_text((unsigned int)minute, 2, part, sizeof part); APPEND(part);
    APPEND(hour >= 12 ? " PM" : " AM");
#undef APPEND
}

/* ---- DATE/TIME ---------------------------------------------------------- */

static int datetime_order = 0;

static int datetime_order_now(void)
{
    return xpp_focal_editor_datetime_order_from_key((int)ui_property_value(XPP_FOCAL_PROP_DATE_FORMAT));
}

static void datetime_read(int values[FOCAL_EDITOR_FIELDS])
{
    struct FM_XppCalendar calendar;
    int order, year, month, day;
    if (!FM_XppFocal_BodyCalendarRead(&calendar)) return;
    order = datetime_order_now();
    datetime_order = order;
    year = calendar.year;
    month = calendar.month;
    day = calendar.day;
    values[XPP_FOCAL_EDITOR_DATETIME_FORMAT] = order;
    values[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_YEAR)] = year;
    values[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_MONTH)] = month;
    values[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_DAY)] = day;
    values[XPP_FOCAL_EDITOR_DATETIME_HOUR] = calendar.hour % 12u;
    if (!values[XPP_FOCAL_EDITOR_DATETIME_HOUR]) values[XPP_FOCAL_EDITOR_DATETIME_HOUR] = 12;
    values[XPP_FOCAL_EDITOR_DATETIME_MINUTE] = calendar.minute;
    values[XPP_FOCAL_EDITOR_DATETIME_AM_PM] = calendar.hour >= 12u;
    xpp_focal_editor_datetime_clamp(values);
}

static void datetime_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS],
                           int *minimum, int *maximum)
{
    xpp_focal_editor_datetime_range(field, values, minimum, maximum);
}

static const char *datetime_separator(unsigned int field)
{
    if (field == XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE ||
        field == XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE)
        return datetime_order == 1 ? "/" : ".";
    if (field == XPP_FOCAL_EDITOR_DATETIME_HOUR) return ":";
    return 0;
}

static void datetime_format(unsigned int field, int value, char *out,
                            unsigned int capacity)
{
    static const char *const formats[3] = {"YY.MM.DD", "MM/DD/YY", "DD.MM.YY"};
    if (!capacity) return;
    out[0] = '\0';
    switch (field) {
    case XPP_FOCAL_EDITOR_DATETIME_FIRST_DATE:
    case XPP_FOCAL_EDITOR_DATETIME_SECOND_DATE:
    case XPP_FOCAL_EDITOR_DATETIME_THIRD_DATE:
        number_text((unsigned int)value,
                    xpp_focal_editor_datetime_part(datetime_order, field) == XPP_FOCAL_EDITOR_DATE_YEAR ?
                    4u : 2u, out, capacity);
        break;
    case XPP_FOCAL_EDITOR_DATETIME_HOUR:
    case XPP_FOCAL_EDITOR_DATETIME_MINUTE:
        number_text((unsigned int)value, 2, out, capacity);
        break;
    case XPP_FOCAL_EDITOR_DATETIME_AM_PM:
        copy_text(out, capacity, value ? "PM" : "AM");
        break;
    default:
        copy_text(out, capacity, formats[xpp_focal_editor_datetime_order(value)]);
        break;
    }
}

/* Stock reorders the date fields when the format changes; the staged parts
 * move to their new display positions. */
static void datetime_stepped(unsigned int field, int values[FOCAL_EDITOR_FIELDS])
{
    int after;
    if (field != XPP_FOCAL_EDITOR_DATETIME_FORMAT) return;
    after = xpp_focal_editor_datetime_order(values[XPP_FOCAL_EDITOR_DATETIME_FORMAT]);
    if (after != datetime_order) {
        xpp_focal_editor_datetime_reorder(values, datetime_order, after);
        datetime_order = after;
    }
}

static void datetime_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    int order = xpp_focal_editor_datetime_order(values[XPP_FOCAL_EDITOR_DATETIME_FORMAT]);
    int year = values[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_YEAR)];
    int month = values[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_MONTH)];
    int day = values[xpp_focal_editor_datetime_field(order, XPP_FOCAL_EDITOR_DATE_DAY)];
    int hour = values[XPP_FOCAL_EDITOR_DATETIME_HOUR] % 12 +
        values[XPP_FOCAL_EDITOR_DATETIME_AM_PM] * 12;
    if (order != datetime_order_now())
        (void)FM_XppFocal_applyValue(XPP_FOCAL_PROP_DATE_FORMAT,
            (unsigned int)xpp_focal_editor_datetime_key(order));
    const struct FM_XppCalendar calendar = {
        .year = (unsigned short)year,
        .month = (unsigned char)month,
        .day = (unsigned char)day,
        .hour = (unsigned char)hour,
        .minute = (unsigned char)values[XPP_FOCAL_EDITOR_DATETIME_MINUTE],
    };
    FM_XppFocal_BodyCalendarWrite(&calendar);
}

static const struct Focal_FooterHint datetime_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

static const struct Focal_Editor datetime_editor = {
    .title = XPP_FOCAL_EDITOR_HEADING_DATETIME,
    .footer_hints = datetime_hints,
    .footer_hint_count = sizeof datetime_hints / sizeof datetime_hints[0],
    .field_count = XPP_FOCAL_EDITOR_DATETIME_FIELDS,
    .line_index = {0, 0, 0, 0, 0, 0, 1},
    .group_index = {0, 0, 0, 1, 1, 1, 2},
    .separator = datetime_separator,
    .read = datetime_read,
    .range = datetime_range,
    .format = datetime_format,
    .stepped = datetime_stepped,
    .apply = datetime_apply,
};

/* ---- TIME DIFFERENCE ---------------------------------------------------- */

static unsigned int time_difference_auxiliary_rows(struct Focal_Row *rows)
{
    struct FM_XppCalendar calendar;
    int order, sign, hours, minutes, delta;
    int year, month, day, hour, minute;
    if (!rows) return 0;
    memset(rows, 0, sizeof(*rows) * FOCAL_EDITOR_AUXILIARY_ROWS);
    if (!FM_XppFocal_BodyCalendarRead(&calendar)) return 0;
    order = datetime_order_now();
    year = calendar.year;
    month = calendar.month;
    day = calendar.day;
    hour = calendar.hour;
    minute = calendar.minute;
    Focal_textSet(&rows[0].label, "HOME");
    rows[0].label_role = FOCAL_ASSET_HOME;
    stamp_text(order, year, month, day, hour, minute, rows[0].value.utf8,
               FOCAL_TEXT_BYTES);
    sign = (int)ui_property_value(XPP_FOCAL_PROP_TIME_SIGN);
    hours = (int)ui_property_value(XPP_FOCAL_PROP_TIME_HOUR);
    minutes = (int)ui_property_value(XPP_FOCAL_PROP_TIME_MINUTE);
    delta = (sign ? -1 : 1) * (hours * 60 + minutes * 15);
    xpp_focal_editor_add_minutes(&year, &month, &day, &hour, &minute, delta);
    Focal_textSet(&rows[1].label, "LOCAL");
    rows[1].label_role = FOCAL_ASSET_DESTINATION;
    stamp_text(order, year, month, day, hour, minute, rows[1].value.utf8,
               FOCAL_TEXT_BYTES);
    return FOCAL_EDITOR_AUXILIARY_ROWS;
}

static void time_difference_read(int values[FOCAL_EDITOR_FIELDS])
{
    values[XPP_FOCAL_EDITOR_TIME_SIGN] = (int)ui_property_value(XPP_FOCAL_PROP_TIME_SIGN);
    values[XPP_FOCAL_EDITOR_TIME_HOUR] = (int)ui_property_value(XPP_FOCAL_PROP_TIME_HOUR);
    values[XPP_FOCAL_EDITOR_TIME_MINUTE] = (int)ui_property_value(XPP_FOCAL_PROP_TIME_MINUTE);
}

static void time_difference_range(unsigned int field,
                                  const int values[FOCAL_EDITOR_FIELDS],
                                  int *minimum, int *maximum)
{
    xpp_focal_editor_time_range(field, values, minimum, maximum);
}

static const char *time_difference_separator(unsigned int field)
{
    return field == XPP_FOCAL_EDITOR_TIME_HOUR ? ":" : 0;
}

static void time_difference_format(unsigned int field, int value, char *out,
                                   unsigned int capacity)
{
    if (!capacity) return;
    out[0] = '\0';
    if (field == XPP_FOCAL_EDITOR_TIME_SIGN) {
        out[0] = value ? '-' : '+';
        out[1] = '\0';
    } else if (field == XPP_FOCAL_EDITOR_TIME_HOUR) {
        number_text((unsigned int)value, 2, out, capacity);
    } else {
        number_text((unsigned int)value * 15u, 2, out, capacity);
    }
}

static void time_difference_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    if (values[XPP_FOCAL_EDITOR_TIME_SIGN] != (int)ui_property_value(XPP_FOCAL_PROP_TIME_SIGN))
        (void)FM_XppFocal_applyValue(XPP_FOCAL_PROP_TIME_SIGN, (unsigned int)values[XPP_FOCAL_EDITOR_TIME_SIGN]);
    if (values[XPP_FOCAL_EDITOR_TIME_HOUR] != (int)ui_property_value(XPP_FOCAL_PROP_TIME_HOUR))
        (void)FM_XppFocal_applyValue(XPP_FOCAL_PROP_TIME_HOUR, (unsigned int)values[XPP_FOCAL_EDITOR_TIME_HOUR]);
    if (values[XPP_FOCAL_EDITOR_TIME_MINUTE] != (int)ui_property_value(XPP_FOCAL_PROP_TIME_MINUTE))
        (void)FM_XppFocal_applyValue(XPP_FOCAL_PROP_TIME_MINUTE, (unsigned int)values[XPP_FOCAL_EDITOR_TIME_MINUTE]);
    (void)FM_XppFocal_applyValue(XPP_FOCAL_PROP_TIME_SELECT, 1u); /* LOCAL is the page it opened from. */
}

static const struct Focal_FooterHint time_difference_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

static const struct Focal_Editor time_difference_editor = {
    .title = XPP_FOCAL_EDITOR_HEADING_TIME,
    .footer_hints = time_difference_hints,
    .footer_hint_count = sizeof time_difference_hints / sizeof time_difference_hints[0],
    .field_count = XPP_FOCAL_EDITOR_TIME_FIELDS,
    .read_auxiliary_rows = time_difference_auxiliary_rows,
    .read = time_difference_read,
    .range = time_difference_range,
    .separator = time_difference_separator,
    .format = time_difference_format,
    .apply = time_difference_apply,
};

/* ---- INTERVAL TIMER ----------------------------------------------------- */

static const unsigned int interval_property[XPP_FOCAL_EDITOR_INTERVAL_FIELDS] = {
    XPP_FOCAL_INTERVAL_PROPERTIES
};

static void interval_read(int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    for (field = 0; field < XPP_FOCAL_EDITOR_INTERVAL_FIELDS; ++field) {
        int stored = (int)ui_property_value(interval_property[field]);
        values[field] = field == XPP_FOCAL_EDITOR_INTERVAL_TIMES ?
            xpp_focal_editor_interval_times_read(stored) : stored;
    }
}

static void interval_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS],
                           int *minimum, int *maximum)
{
    xpp_focal_editor_interval_range(field, values, minimum, maximum);
}

static const char *interval_unit(unsigned int field)
{
    static const char *const units[] = {"h", "m", "s", 0};
    return field < XPP_FOCAL_EDITOR_INTERVAL_FIELDS ? units[field] : 0;
}

static void interval_format(unsigned int field, int value, char *out,
                            unsigned int capacity)
{
#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
    if (field == XPP_FOCAL_EDITOR_INTERVAL_TIMES && value == 1000) {
        copy_text(out, capacity, "\xe2\x88\x9e"); /* U+221E as editor text */
        return;
    }
#endif
    number_text((unsigned int)value,
                field == XPP_FOCAL_EDITOR_INTERVAL_HOUR ? 1u :
                field == XPP_FOCAL_EDITOR_INTERVAL_TIMES ? 3u : 2u,
                out, capacity);
}

#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
#include "xpp_icons.h"
extern const unsigned char focal_infinity_gvff[];
XPP_ICON(focal_infinity_icon, 48, 32, focal_infinity_gvff);
#endif

static unsigned int interval_value_vector(unsigned int field, int value)
{
#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
    /* The stock infinity icon has its own white box and dark glyph; this
     * mod-owned two-loop vector (infinity.svg) tints with the theme text
     * colour like the numerals, in both focus states, with no box. The
     * stock font has no U+221E glyph (text renders blank). */
    if (field == XPP_FOCAL_EDITOR_INTERVAL_TIMES && value == 1000)
        return XPP_ICON_WORD(focal_infinity_icon);
#endif
    (void)field; (void)value;
    return 0;
}

static void interval_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    for (field = 0; field < XPP_FOCAL_EDITOR_INTERVAL_FIELDS; ++field) {
        int stored = (int)ui_property_value(interval_property[field]);
        int current = field == XPP_FOCAL_EDITOR_INTERVAL_TIMES ?
            xpp_focal_editor_interval_times_read(stored) : stored;
        if (values[field] != current) {
            int apply = field == XPP_FOCAL_EDITOR_INTERVAL_TIMES ?
                xpp_focal_editor_interval_times_apply(values[field]) : values[field];
            (void)FM_XppFocal_applyValue(interval_property[field],
                                          (unsigned int)apply);
        }
    }
}

static const struct Focal_FooterHint interval_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "END"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

/* The X70 interval page: the interval under its stock clock heading, the
 * number of times under its centered count heading, and the page's ›. */
static const struct Focal_EditorPageLayout interval_layout = {
    .sections = {
        {XPP_FOCAL_EDITOR_HEADING_INTERVAL, 0, 3},
        {XPP_FOCAL_EDITOR_HEADING_COUNT, 0, 1, .centered = 1},
    },
    .disclosure = 1,
    .wheel_neighbors = 2,
};

/* Stock's END on the last interval field runs the start function (sets
 * STATUS=1, COUNT=0, requests record selector (2, 0x25) and dispatches),
 * which arms the run and leaves the menu. Call it directly: values are
 * already applied by the editor component before accepted runs, and the
 * menu_setparam path cannot set STATUS (no conversion table for 443). */
volatile int FM_XppFocal_interval_start_result;
volatile int FM_XppFocal_interval_busy_result;
extern int ui_busy_check(int request);
extern int x70_menu_post(void (*callback)(void));

#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
static void interval_start_later(void)
{
    int (*start)(void) = (int (*)(void))(unsigned int)XPP_INTERVAL_START_FUNCTION;
    FM_XppFocal_interval_busy_result = ui_busy_check(0x60);
    FM_XppFocal_interval_start_result = start();
}
#endif

static int interval_accepted(const int values[FOCAL_EDITOR_FIELDS])
{
    (void)values;
#ifdef XPP_FOCAL_INTERVAL_TIMES_INFINITY
    /* The stock start function refuses while a record request is held
     * (ui_busy_check(0x60) != 0 in the editor context, measured), so post
     * it to the UI task and let it run once the editor has closed. */
    return x70_menu_post(interval_start_later) >= 0;
#else
    return 0;
#endif
}

static const struct Focal_Editor interval_editor = {
    .title = XPP_FOCAL_EDITOR_HEADING_INTERVAL,
    .footer_hints = interval_hints,
    .footer_hint_count = sizeof interval_hints / sizeof interval_hints[0],
    .field_count = XPP_FOCAL_EDITOR_INTERVAL_FIELDS,
    .page_layout = &interval_layout,
    .separator = interval_unit,
    .read = interval_read,
    .range = interval_range,
    .format = interval_format,
    .value_vector = interval_value_vector,
    .apply = interval_apply,
    .accepted = interval_accepted,
};

#ifdef XPP_FOCAL_EDITOR_FOCAL_LENGTH_TABLE
extern __attribute__((long_call)) unsigned int setp_get_body(unsigned int property, unsigned int bank);

/* The focal length in mm stock keeps for a lens of MOUNT ADAPTOR SETTING, or 0
 * for a lens whose focal length is fixed. */
unsigned int FM_XppFocal_mountFocalLength(unsigned int lens)
{
    return lens < XPP_FOCAL_MOUNT_LENS_SETTABLE ? 0 :
        setp_get_body(XPP_FOCAL_PROP_MOUNT_FOCAL_LENGTH + lens, 0);
}

static void focal_length_read(int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int mm = FM_XppFocal_mountFocalLength((unsigned int)ui_property_value(XPP_FOCAL_PROP_MOUNT_LENS));
    values[0] = (int)(mm / 100u % 10u);
    values[1] = (int)(mm / 10u % 10u);
    values[2] = (int)(mm % 10u);
}

static void focal_length_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS],
                               int *minimum, int *maximum)
{
    xpp_focal_editor_focal_length_range(field, values, minimum, maximum);
}

static const char *focal_length_unit(unsigned int field)
{
    return field + 1u == XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS ? "mm" : 0;
}

static void focal_length_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    (void)field;
    number_text((unsigned int)value, 1, out, capacity);
}

/* Stock's setter writes LENS 6 for any lens in use that is not LENS 5. */
static void focal_length_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    int current[FOCAL_EDITOR_FIELDS];
    unsigned int field;
    if ((unsigned int)ui_property_value(XPP_FOCAL_PROP_MOUNT_LENS) < XPP_FOCAL_MOUNT_LENS_SETTABLE) return;
    focal_length_read(current);
    for (field = 0; field < XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS; ++field)
        if (values[field] != current[field])
            (void)FM_XppFocal_applyValue(XPP_FOCAL_PROP_FOCAL_LENGTH_DIGITS + field,
                                         (unsigned int)values[field]);
}

static const struct Focal_FooterHint focal_length_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

static const struct Focal_Editor focal_length_editor = {
    .title = XPP_FOCAL_EDITOR_HEADING_FOCAL_LENGTH,
    .footer_hints = focal_length_hints,
    .footer_hint_count = sizeof focal_length_hints / sizeof focal_length_hints[0],
    .field_count = XPP_FOCAL_EDITOR_FOCAL_LENGTH_FIELDS,
    .separator = focal_length_unit,
    .read = focal_length_read,
    .range = focal_length_range,
    .format = focal_length_format,
    .apply = focal_length_apply,
};
#endif

int FM_XppFocal_editorForTable(unsigned int table_id, const struct Focal_Editor **out)
{
    const struct Focal_Editor *editor = 0;
    switch (table_id) {
    case XPP_FOCAL_EDITOR_DATETIME_TABLE: editor = &datetime_editor; break;
    case XPP_FOCAL_EDITOR_TIME_TABLE: editor = &time_difference_editor; break;
    case XPP_FOCAL_EDITOR_INTERVAL_TABLE: editor = &interval_editor; break;
#ifdef XPP_FOCAL_EDITOR_FOCAL_LENGTH_TABLE
    case XPP_FOCAL_EDITOR_FOCAL_LENGTH_TABLE: editor = &focal_length_editor; break;
#endif
    default: break;
    }
    if (out) *out = editor;
    return editor != 0;
}
