/* The X-T3's clock and date format for the DATE/TIME editor (date_time_editor.h). The clock is
 * stock's calendar: calendar_read answers the six bytes year-2000, month, day, hour, minute,
 * second, avout_write_calendar sets it. The date format is the setting of the stock table that
 * SET UP > USER SETTING > DATE/TIME lists first; its captions are that table's own. */
#include "date_time_editor.h"
#include "focal_xt3_menu_model.h"
#include "xpp_menu_lists.h"
#include "focal_xt3_stock_ids.h"
#include <limits.h>

enum {
    DATE_FORMAT_PROPERTY = FOCAL_XP4_PROPERTY_DATE_FORMAT,
    SET_UP_TAB_KEY = FOCALIZED_XT3_KEY_SET_UP,
    USER_SETTING_ROW = FOCAL_XP4_USER_SETTING_ROW, /* SET UP's row key of the USER SETTING page */
    DATE_TIME_ROW = FOCAL_XP4_DATE_TIME_ROW,       /* USER SETTING's row key of DATE/TIME */
    DATE_FORMAT_ROW = 0,      /* DATE/TIME's first row: the date format table */
    CAPTION_WORD = 2,         /* a value row's caption word */
    ROW_LIMIT = 64,           /* the longest stock row list */
    APPLY_FLAGS = FOCALIZED_XT3_APPLY_FLAGS,    /* the flags stock records with a value it applies from a list */
    CALENDAR_EVENT_TAG = FOCALIZED_XT3_CALENDAR_EVENT_TAG,   /* an event tag (class 0x103), not an address */
};
#define ROW_END (INT_MAX - 1)

struct xt3_calendar_date { unsigned short year; unsigned char month, day; };
struct xt3_calendar_time { unsigned char hour, minute, second; };
struct xt3_calendar_input {
    const struct xt3_calendar_date *date;
    const struct xt3_calendar_time *time;
    unsigned int token; /* the whole event token: stock's writer loads this word and its completion
                           (UI message 0x8029) hands it back, which is what releases the token */
};

extern struct menu_table *menu_table_by_key(unsigned int key);
extern unsigned int setp_effective_get(unsigned int property);
extern void menu_setparam(unsigned int property, unsigned int row, unsigned int flags);
extern void setp_apply_row(unsigned int property, unsigned int value);
extern void ui_setp_publish_after_apply(void);
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c,
                          unsigned int d);
extern void calendar_read(unsigned char *fields);
extern int avout_write_calendar(const struct xt3_calendar_input *input);
extern unsigned int ui_allocate_event_token(unsigned int tag);

/* The child of the row with `key` in `table`, 0 when it has none. */
static const struct menu_table *child_of(const struct menu_table *table, unsigned int key)
{
    unsigned int row;
    if (!table || !table->rows) return 0;
    for (row = 0; row < ROW_LIMIT && (unsigned int)table->rows[row].key != ROW_END; ++row)
        if ((unsigned int)table->rows[row].key == key)
            return (const struct menu_table *)table->rows[row].child;
    return 0;
}

static const struct menu_table *format_table(void)
{
    const struct menu_table *page = child_of(menu_table_by_key(SET_UP_TAB_KEY), USER_SETTING_ROW);
    const struct menu_table *date_time = child_of(page, DATE_TIME_ROW);
    return child_of(date_time, DATE_FORMAT_ROW);
}

static int format_get(void)
{
    return (int)setp_effective_get(DATE_FORMAT_PROPERTY);
}

static void setting_set(unsigned int property, unsigned int key)
{
    menu_setparam(property, key, APPLY_FLAGS);
    setp_apply_row(property, key);
    ui_exe_record(0, 0, 0, 0, 0);
    ui_setp_publish_after_apply();
}

static void format_set(int key) { setting_set(DATE_FORMAT_PROPERTY, (unsigned int)key); }

#ifdef FOCAL_XT3_PROPERTY_CLOCK_HOURS
enum { HOURS_24 = 0, HOURS_AM_PM = 1 };

static int hours_24_get(void) { return setp_effective_get(FOCAL_XT3_PROPERTY_CLOCK_HOURS) == HOURS_24; }
static void hours_24_set(int on) { setting_set(FOCAL_XT3_PROPERTY_CLOCK_HOURS, on ? HOURS_24 : HOURS_AM_PM); }
#endif

static int format_label(int key, char *out, unsigned int capacity)
{
    const struct menu_table *table = format_table();
    unsigned int row;
    if (!table || !table->rows || !table->resources) return 0;
    for (row = 0; row < ROW_LIMIT && (unsigned int)table->rows[row].key != ROW_END; ++row)
        if ((int)table->rows[row].key == key)
            return Focalized_xt3ResourceText(table->resources[row].words[CAPTION_WORD], out, capacity);
    return 0;
}

static void clock_read(struct Focalized_DateTime *now)
{
    unsigned char fields[6] = {0};
    calendar_read(fields);
    now->year = (unsigned short)(2000u + fields[0]);
    now->month = fields[1];
    now->day = fields[2];
    now->hour = fields[3];
    now->minute = fields[4];
}

static void clock_write(const struct Focalized_DateTime *then)
{
    struct xt3_calendar_date date = {then->year, then->month, then->day};
    struct xt3_calendar_time time = {then->hour, then->minute, 0};
    struct xt3_calendar_input input = {&date, &time, 0};
    input.token = ui_allocate_event_token(CALENDAR_EVENT_TAG);
    (void)avout_write_calendar(&input);
}

const struct Focalized_DateTimeClock Focalized_dateTimeClock = {
    .format_count = 3,
    .format_get = format_get,
    .format_set = format_set,
    .format_label = format_label,
    .read = clock_read,
    .write = clock_write,
#ifdef FOCAL_XT3_PROPERTY_CLOCK_HOURS
    .hours_24_get = hours_24_get,
    .hours_24_set = hours_24_set,
#endif
#ifdef FOCAL_XT3_WHEEL_LISTS
    .format_first = 1,
#endif
};
