/* The pages stock draws as wheels, set inside the menu: one editor (menu_editor.h) for them all, read from
 * stock's own tables. The page's table opens one table per wheel, whose rows are the wheel's values from the
 * top down.
 *
 * As on stock, a step is applied at once through the setting's own setter, which may move the other wheels
 * (24 hours take no minutes), so every wheel is read again after it; a value stock refuses now is on the
 * wheel, dimmed, and a step goes past it; and BACK puts back what the page opened with. A page whose setting is a string (the instax
 * SSID and its password) is written on OK alone, as stock writes it.
 *
 * Everything runs on the UI task, from the editor's own events. */
#include "xt3_wheel_editor.h"
#include "menu_editor.h"
#include "MenuStack.h"
#include "date_time_editor.h"
#include "focal_editor.h"
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "fm_stock_menu_xp4.h"
#include "fm_menu_events.h"
#include "xpp_menu_lists.h"
#include "xt3_film_icons.h"
#include <string.h>

enum {
    ROW_REFUSED = 2,        /* menucom_request: 2 dims a value, */
    ROW_LEFT_OUT = 3,       /* 3 leaves it out */
    OFFERED_ROWS = 64,      /* the longest wheel whose values are asked one by one */
    WHEEL_ROWS = 1024,
    RESTORE_PASSES = 3,     /* wheels whose setters move each other settle in two */
    TITLE_WORD = 0, ICON_WORD = 1, VALUE_WORD = 2, DETAIL_WORD = 3,
    ICON_FIRST = 0xff,      /* the top byte of a stock icon id */
};

enum wheel_page {
    WHEEL_NONE, WHEEL_FOCAL_LENGTH, WHEEL_BKT_MANUAL, WHEEL_BKT_AUTO, WHEEL_TIME_CODE, WHEEL_SSID,
    WHEEL_MOVIE, WHEEL_HIGH_SPEED, WHEEL_INTERVAL,
    WHEEL_DATE_TIME,
};

static const struct { unsigned short property; unsigned char page; } wheel_pages[] = {
#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
    {FOCAL_XP4_WHEELS_FOCAL_LENGTH, WHEEL_FOCAL_LENGTH},
    {FOCAL_XP4_WHEELS_FOCUS_BKT_MANUAL, WHEEL_BKT_MANUAL},
    {FOCAL_XP4_WHEELS_FOCUS_BKT_AUTO, WHEEL_BKT_AUTO},
    {FOCAL_XP4_WHEELS_TIME_CODE, WHEEL_TIME_CODE},
    {FOCAL_XP4_WHEELS_SSID, WHEEL_SSID},
    {FOCAL_XP4_PROPERTY_MOVIE_MODE, WHEEL_MOVIE},
    {FOCAL_XP4_WHEELS_HIGH_SPEED_REC, WHEEL_HIGH_SPEED},
    {FOCAL_XP4_WHEELS_INTERVAL, WHEEL_INTERVAL},
#endif
    {FOCAL_XP4_PROPERTY_DATE_TIME, WHEEL_DATE_TIME}, /* date_time_editor.c's own fields, under stock's title */
    {0, WHEEL_NONE},
};

static enum wheel_page page_of(unsigned int property)
{
    unsigned int at;
    for (at = 0; property && wheel_pages[at].property; ++at)
        if (wheel_pages[at].property == property) return (enum wheel_page)wheel_pages[at].page;
    return WHEEL_NONE;
}

int Focalized_xt3WheelPage(unsigned int property) { return page_of(property) != WHEEL_NONE; }

/* One wheel. A value is its place among the values listed now, counted from the wheel's bottom: UP goes to
 * the row above. */
struct wheel {
    const struct menu_table *table;
    unsigned int opened;                /* the key held when the page opened */
    unsigned int listed[OFFERED_ROWS / 32];  /* bit n: the n-th row from the bottom is on the wheel, */
    unsigned int refused[OFFERED_ROWS / 32]; /* and stock does not take it now */
    unsigned short rows;
    unsigned short held;                /* the place of the row it holds */
};

/* The page that is open. The menu opens one editor at a time. */
static struct {
    struct Focal_Editor editor;
    struct Focal_EditorPageLayout layout;
    struct wheel wheel[FOCAL_EDITOR_FIELDS];
    unsigned char page;
    unsigned char count;                /* the wheels of the setting, on one page or two */
    unsigned char first, shown;         /* those of the page on screen */
    char mark[FOCAL_EDITOR_SECTIONS][8]; /* the headings that are icons */
    FM_MenuId row;
} wheels;

static unsigned int key_at(const struct wheel *wheel, unsigned int place)
{
    return wheel->table->rows[wheel->rows - 1u - place].key;
}

static int asked(const struct wheel *wheel) { return wheel->rows <= OFFERED_ROWS; }
static int bit(const unsigned int *bits, unsigned int place) { return bits[place / 32u] >> (place % 32u) & 1u; }
static void mark(unsigned int *bits, unsigned int place) { bits[place / 32u] |= 1u << (place % 32u); }
static int lists(const struct wheel *wheel, unsigned int place) { return !asked(wheel) || bit(wheel->listed, place); }
static int takes(const struct wheel *wheel, unsigned int place) { return !asked(wheel) || !bit(wheel->refused, place); }

/* The place of value `value`, or the wheel's last place; and the value at place `place`. */
static unsigned int place_of(const struct wheel *wheel, int value)
{
    unsigned int place;
    if (value < 0) value = 0;
    if (!asked(wheel)) return (unsigned int)value < wheel->rows ? (unsigned int)value : wheel->rows - 1u;
    for (place = 0; place + 1u < wheel->rows; ++place)
        if (lists(wheel, place) && !value--) break;
    return place;
}
static int value_at(const struct wheel *wheel, unsigned int place)
{
    unsigned int at;
    int value = 0;
    if (!asked(wheel)) return (int)place;
    for (at = 0; at < place; ++at) value += lists(wheel, at) != 0;
    return value;
}

/* A mod's own value of a stock setting (lib/menu-stock-choices): stock holds the value it is made from. */
extern int xpp_menu_stock_extra(unsigned int setting, unsigned int *key) __attribute__((weak));

static unsigned int held_key(const struct wheel *wheel)
{
    unsigned int extra;
    if (xpp_menu_stock_extra && xpp_menu_stock_extra(wheel->table->property, &extra)) return extra;
    const unsigned int listed = Focalized_xppListedKey(wheel->table->index, wheel->table->property);
    return listed == XPP_MENU_ROW_END ? Focalized_xppShownKey(wheel->table->property) : listed;
}

static int wheel_apply(const struct wheel *wheel, unsigned int key)
{
    return Focalized_xppTableKeyApply(wheel->table->index, wheel->table->property, key);
}

/* Ask stock for wheel `wheel`'s values and return the one it holds. */
static int wheel_read(struct wheel *wheel)
{
    const unsigned int held = held_key(wheel);
    unsigned int place;
    memset(wheel->listed, 0, sizeof wheel->listed);
    memset(wheel->refused, 0, sizeof wheel->refused);
    wheel->held = 0;
    for (place = 0; place < wheel->rows; ++place) {
        const unsigned int key = key_at(wheel, place);
        int state = 0;
        if (key == held) wheel->held = (unsigned short)place;
        else if (asked(wheel)) state = Focalized_xppRowState(wheel->table->property, key);
        if (!asked(wheel) || state >= ROW_LEFT_OUT) continue;
        mark(wheel->listed, place);
        if (state >= ROW_REFUSED) mark(wheel->refused, place);
    }
    return value_at(wheel, wheel->held);
}

static void wheels_read(int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    Focalized_xppRowStatesForget();
    for (field = 0; field < wheels.shown; ++field) values[field] = wheel_read(&wheels.wheel[wheels.first + field]);
}

static void wheels_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS], int *minimum, int *maximum)
{
    const struct wheel *wheel = &wheels.wheel[wheels.first + field];
    const int count = value_at(wheel, wheel->rows);
    (void)values;
    *minimum = 0;
    *maximum = count ? count - 1 : 0;
}

#ifdef FOCAL_XT3_WHEEL_LISTS
static int wheels_offered(unsigned int field, int value)
{
    const struct wheel *wheel = &wheels.wheel[wheels.first + field];
    return takes(wheel, place_of(wheel, value));
}
#endif

/* A value's words: stock's text or number, else the icon it is drawn by. */
static void wheels_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    const struct wheel *wheel = &wheels.wheel[wheels.first + field];
    const unsigned int raw = wheel->rows - 1u - place_of(wheel, value);
    const unsigned int *words = wheel->table->resources[raw].words;
    char glyph[5];
    if (!capacity) return;
    out[0] = 0;
    if (Focalized_xt3ResourceText(words[VALUE_WORD], out, capacity) || capacity < sizeof glyph) return;
    if (Focalized_xt3IconGlyph(words[VALUE_WORD] >> 24 == ICON_FIRST ? words[VALUE_WORD] : words[ICON_WORD],
                               FOCALIZED_XT3_ICON_BADGE, glyph))
        memcpy(out, glyph, sizeof glyph);
}

/* One step: to the next value that way stock takes, as its own wheel goes. */
static void wheels_stepped(unsigned int field, int values[FOCAL_EDITOR_FIELDS])
{
    struct wheel *wheel = &wheels.wheel[wheels.first + field];
    const unsigned int held = wheel->held;
    const int up = value_at(wheel, held) + 1 == values[field] ||
        (values[field] == 0 && value_at(wheel, held) != 1);
    unsigned int place = held, key, left;
    for (left = wheel->rows; left; --left) {
        place = up ? (place + 1u < wheel->rows ? place + 1u : 0u) : (place ? place : wheel->rows) - 1u;
        if (place == held || (lists(wheel, place) && takes(wheel, place))) break;
    }
    if (place != held) {
        key = key_at(wheel, place);
        (void)wheel_apply(wheel, key);
        wheels_read(values);
        /* Stock did not take it: the next step goes past it. */
        if (asked(wheel) && key_at(wheel, wheel->held) != key) mark(wheel->refused, place);
    }
    values[field] = value_at(wheel, wheel->held);
}

static void wheels_cancel(void)
{
    unsigned int pass, field;
    for (pass = 0; pass < RESTORE_PASSES; ++pass) {
        int changed = 0;
        for (field = 0; field < wheels.count; ++field) {
            const struct wheel *wheel = &wheels.wheel[field];
            if (held_key(wheel) == wheel->opened) continue;
            changed = 1;
            (void)wheel_apply(wheel, wheel->opened);
        }
        if (!changed) break;
    }
}

#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
/* xt3_menu_tree.c: open stock's menu at row `id` once this frame is over. */
extern int Focalized_xt3TreeHandOff(FM_MenuId id);
extern void ui_exe_record(unsigned int command, unsigned int argument, unsigned int a, unsigned int b, unsigned int c);
/* Hands TIME CODE's four numbers to the running time code, as the command recorded last asks (2: MANUAL INPUT). */
extern void time_code_setup(void);
enum { UI_COMMAND_TIME_CODE = 0x2e, TIME_CODE_MANUAL = 2, FOCUS_BKT_MANUAL = 0, FOCUS_BKT_AUTO = 1,
       HIGH_SPEED_ON = 0 };
#endif

/* OK. The wheels are stored already; what is left is what stock's page does as it closes. */
static void wheels_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    (void)values;
#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
    switch (wheels.page) {
    case WHEEL_BKT_MANUAL:
        (void)Focalized_xppKeyApply(FOCAL_XP4_PROPERTY_FOCUS_BKT, FOCUS_BKT_MANUAL);
        break;
    case WHEEL_BKT_AUTO:
        /* The focus range is set on the live image, a screen of stock's. */
        (void)Focalized_xppKeyApply(FOCAL_XP4_PROPERTY_FOCUS_BKT, FOCUS_BKT_AUTO);
        (void)Focalized_xt3TreeHandOff(wheels.row);
        break;
    case WHEEL_HIGH_SPEED:
        /* The rates are of the list's ON: it is on from here, also when only RIGHT opened them. */
        (void)Focalized_xppKeyApply(FOCAL_XP4_PROPERTY_HIGH_SPEED_REC, HIGH_SPEED_ON);
        break;
    case WHEEL_TIME_CODE:
        ui_exe_record(UI_COMMAND_TIME_CODE, TIME_CODE_MANUAL, 0, 0, 0);
        time_code_setup();
        ui_exe_record(0, 0, 0, 0, 0);
        break;
    default:
        break;
    }
#endif
}

static const char *wheels_unit(unsigned int field)
{
    const int last = field + 1u == wheels.shown;
    switch (wheels.page) {
    case WHEEL_FOCAL_LENGTH: return last ? "mm" : 0;
    case WHEEL_BKT_MANUAL:
    case WHEEL_BKT_AUTO: return last ? "s" : 0;
    case WHEEL_TIME_CODE: return last ? 0 : field == 2 ? "." : ":";
    case WHEEL_INTERVAL: return field == 0 ? "h" : field == 1 ? "m" : field == 2 ? "s" : 0;
    default: return 0;
    }
}

/* The wheels of `page`: every row opens a table of plain values. */
static unsigned int wheels_find(const struct menu_table *page)
{
    unsigned int count, rows;
    for (count = 0; page->rows[count].key != XPP_MENU_ROW_END; ++count) {
        const struct menu_table *table;
        if (count >= FOCAL_EDITOR_FIELDS) return 0;
        table = (const struct menu_table *)(uintptr_t)page->rows[count].child;
        if (!table || !table->rows || !table->resources) return 0;
        for (rows = 0; rows < WHEEL_ROWS && table->rows[rows].key != XPP_MENU_ROW_END; ++rows)
            if (table->rows[rows].child) return 0;
        if (!rows || rows == WHEEL_ROWS) return 0;
        wheels.wheel[count].table = table;
        wheels.wheel[count].rows = (unsigned short)rows;
        wheels.wheel[count].opened = held_key(&wheels.wheel[count]);
    }
    return count;
}

#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
#ifndef FOCAL_XT3_WHEEL_LISTS
static void movie_detail(const int values[FOCAL_EDITOR_FIELDS], char *out, unsigned int capacity);
#endif
static void interval_read(int values[FOCAL_EDITOR_FIELDS]);
static const struct Focal_Editor start_editor;
#endif

#ifdef FOCAL_XT3_WHEEL_LISTS
/* ---- The lists' page: what stock writes above and under its wheels ------------------------------ */

/* Stock's text number `what` of its live screens, in a buffer of its own: the time left to record, empty
 * without a card. */
extern const char *live_screen_text(unsigned int what);
enum { LIVE_TEXT_MOVIE_TIME = 0xf };
/* MOVIE MODE's two notices: whether the HDMI clean output works, and whether the shutter speed is bound to
 * the frame rate. */
extern int movie_hdmi_clean_works(void);
extern int movie_shutter_bound(void);
/* FULL HD HIGH SPEED REC's value as its row shows it ("4x 59.94P"): the slow motion comes first. */
extern const char *high_speed_rec_text(void);
extern unsigned int menu_value_resource(unsigned int table, unsigned int property, unsigned int key, unsigned int word);

#define KEY_BACK "\xef\x80\x80"
#define KEY_OK "\xef\x80\x81"
#define GLYPH_HOUSE "\xef\x83\x85"
#define GLYPH_TRAVEL "\xef\x83\x84"

static void text_copy(char *out, const char *text, unsigned int capacity)
{
    unsigned int at;
    for (at = 0; text && at + 1u < capacity && text[at]; ++at) out[at] = text[at];
    if (capacity) out[at] = 0;
}

static unsigned int slow_motion(void)
{
    static const struct { unsigned char factor; unsigned short text; } words[] = {
        {2, FOCAL_XP4_TEXT_SLOW_MOTION_2X}, {4, FOCAL_XP4_TEXT_SLOW_MOTION_4X}, {5, FOCAL_XP4_TEXT_SLOW_MOTION_5X},
        {8, FOCAL_XP4_TEXT_SLOW_MOTION_8X}, {10, FOCAL_XP4_TEXT_SLOW_MOTION_10X},
    };
    const char *text = high_speed_rec_text();
    unsigned int factor = 0, at;
    for (at = 0; text && at < 4u && text[at] && text[at] != 'x'; ++at)
        if (text[at] >= '0' && text[at] <= '9') factor = factor * 10u + (unsigned int)(text[at] - '0');
    for (at = 0; at < sizeof words / sizeof *words; ++at) if (words[at].factor == factor) return words[at].text;
    return 0;
}

static void movie_text(enum Focal_EditorLine line, const int values[FOCAL_EDITOR_FIELDS], char *out,
                       unsigned int capacity)
{
    const int high_speed = wheels.page == WHEEL_HIGH_SPEED;
    int hdmi;
    (void)values;
    if (capacity) out[0] = 0;
    switch (line) {
    case FOCAL_EDITOR_LINE_BAND_LEFT: {
        const struct wheel *wheel = &wheels.wheel[0];
        const unsigned int text = high_speed ? slow_motion() :
            wheel->table->resources[wheel->rows - 1u - wheel->held].words[DETAIL_WORD];
        if (text) (void)Focalized_xt3ResourceText(text, out, capacity);
        break;
    }
    case FOCAL_EDITOR_LINE_BAND_RIGHT:
        text_copy(out, live_screen_text(LIVE_TEXT_MOVIE_TIME), capacity);
        break;
    case FOCAL_EDITOR_LINE_NOTICE:
    case FOCAL_EDITOR_LINE_NOTICE_LAST:
        if (high_speed) break;
        hdmi = !movie_hdmi_clean_works();
        if (line == FOCAL_EDITOR_LINE_NOTICE && hdmi)
            (void)Focalized_xt3ResourceText(FOCAL_XP4_TEXT_HDMI_CLEAN_OUTPUT, out, capacity);
        else if ((line == FOCAL_EDITOR_LINE_NOTICE_LAST) == hdmi && movie_shutter_bound())
            (void)Focalized_xt3ResourceText(FOCAL_XP4_TEXT_SHUTTER_BOUND, out, capacity);
        break;
    default:
        break;
    }
}

/* DATE/TIME's first line: the zone the clock is in, the home one or the one travelled to. */
static void date_text(enum Focal_EditorLine line, const int values[FOCAL_EDITOR_FIELDS], char *out,
                      unsigned int capacity)
{
    enum { AWAY = 1, ZONE_WORD = 1, CITY_WORD = 6, GLYPH = 4 };
    const int away = Focalized_xppShownKey(FOCAL_XP4_PROPERTY_TIME_DIFFERENCE) == AWAY;
    const unsigned int property = away ? FOCAL_XP4_PROPERTY_ZONE_LOCAL : FOCAL_XP4_PROPERTY_ZONE_HOME;
    const unsigned int table = away ? FOCAL_XP4_TABLE_ZONE_LOCAL : FOCAL_XP4_TABLE_ZONE_HOME;
    unsigned int key, zone, city, length;
    (void)values;
    if (capacity) out[0] = 0;
    if (line != FOCAL_EDITOR_LINE_HEAD || capacity <= GLYPH) return;
    key = Focalized_xppShownKey(property);
    zone = menu_value_resource(table, property, key, ZONE_WORD);
    city = menu_value_resource(table, property, key, CITY_WORD);
    if (!zone || !Focalized_xt3ResourceText(zone, out + GLYPH, capacity - GLYPH)) return;
    memcpy(out, away ? GLYPH_TRAVEL : GLYPH_HOUSE, GLYPH - 1);
    out[GLYPH - 1] = ' ';
    length = (unsigned int)strlen(out);
    if (!city || length + 2u >= capacity) return;
    out[length++] = ' ';
    out[length] = 0;
    (void)Focalized_xt3ResourceText(city, out + length, capacity - length);
}

#define LISTS_FOOT .confirm_key = KEY_OK, .confirm = FOCAL_XP4_TEXT_SET, .cancel_key = KEY_BACK, \
                   .cancel = FOCAL_XP4_TEXT_CANCEL
static const struct Focal_EditorLists wheel_lists = {
    .accent = FOCAL_ACCENT_RED, .offered = wheels_offered, LISTS_FOOT,
};
static const struct Focal_EditorLists movie_lists = {
    .accent = FOCAL_ACCENT_RED, .band = 1, .offered = wheels_offered, .text = movie_text, LISTS_FOOT,
};
static const struct Focal_EditorLists digit_lists = {.accent = FOCAL_ACCENT_BLUE, LISTS_FOOT};
static const struct Focal_EditorLists date_lists = {
    .accent = FOCAL_ACCENT_BLUE, .head = 1, .text = date_text, LISTS_FOOT,
};
#endif

static const struct Focal_Editor *wheels_open(const struct menu_table *page)
{
    struct Focal_Editor *const editor = &wheels.editor;
    struct Focal_EditorPageLayout *const layout = &wheels.layout;
    const unsigned int count = wheels_find(page);
    if (!count) return 0;
    editor->field_count = wheels.count = wheels.shown = (unsigned char)count;
    editor->title = wheels.wheel[0].table->resources[0].words[TITLE_WORD];
    if (!editor->title) {
        struct FM_MenuNode node;
        if (FM_Menu_getNode(wheels.row, &node) == FM_Result_DONE) editor->title = node.label.resource;
    }
    editor->page_layout = layout;
    editor->separator = wheels_unit;
    editor->read = wheels_read;
    editor->range = wheels_range;
    editor->format = wheels_format;
    editor->apply = wheels_apply;
    editor->stepped = wheels_stepped;
    editor->cancel = wheels_cancel;
    layout->columns = 1;
    layout->wheel_neighbors = 2;
    layout->sections[0].fields = (unsigned char)count;
#ifdef FOCAL_XT3_WHEEL_LISTS
    layout->lists = &wheel_lists;
#endif
#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
    if (wheels.page == WHEEL_INTERVAL) {
        /* The interval and the number of times, then the start waiting time, which stock's tables number as
         * a page of its own. */
        while (wheels.shown && wheels.wheel[wheels.shown - 1u].table->index != wheels.wheel[0].table->index)
            --wheels.shown;
        if (count - wheels.shown != start_editor.field_count || wheels.shown < 2u) return 0;
        editor->field_count = wheels.shown;
        editor->read = interval_read;
        editor->next = &start_editor;
        layout->columns = 2;
        layout->sections[0] = (struct Focal_EditorSection){.heading = FOCAL_XP4_TEXT_INTERVAL_TIME,
                                                           .fields = (unsigned char)(wheels.shown - 1u)};
        layout->sections[1] = (struct Focal_EditorSection){.heading = FOCAL_XP4_TEXT_NUMBER_OF_TIMES, .fields = 1};
    } else if ((wheels.page == WHEEL_MOVIE || wheels.page == WHEEL_HIGH_SPEED) && count <= FOCAL_EDITOR_SECTIONS) {
        unsigned int at;
        for (at = 0; at < count; ++at) layout->sections[at].fields = 1;
        layout->columns = (unsigned char)count;
#ifdef FOCAL_XT3_WHEEL_LISTS
        layout->lists = &movie_lists;
        if (wheels.page == WHEEL_HIGH_SPEED && count == 2u) {
            static const unsigned int icons[] = {FOCAL_XP4_ICON_PLAYBACK_RATE, FOCAL_XP4_ICON_RECORDING_RATE};
            for (at = 0; at < count; ++at)
                if (Focalized_xt3IconGlyph(icons[at], FOCALIZED_XT3_ICON_BADGE, wheels.mark[at]))
                    layout->sections[at].mark = wheels.mark[at];
        }
#else
        if (wheels.wheel[0].table->resources[0].words[DETAIL_WORD]) layout->detail = movie_detail;
#endif
    } else if (wheels.page == WHEEL_BKT_AUTO) {
        layout->sections[0].heading = FOCAL_XP4_TEXT_INTERVAL;
    } else if (wheels.page == WHEEL_BKT_MANUAL && count > 2u) {
        layout->columns = 3;
        layout->sections[0] = (struct Focal_EditorSection){.heading = FOCAL_XP4_TEXT_FRAMES,
                                                           .fields = (unsigned char)(count - 2u)};
        layout->sections[1] = (struct Focal_EditorSection){.heading = FOCAL_XP4_TEXT_STEP, .fields = 1};
        layout->sections[2] = (struct Focal_EditorSection){.heading = FOCAL_XP4_TEXT_INTERVAL, .fields = 1};
    }
#endif
    return editor;
}

#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
/* ---- INTERVAL TIMER SHOOTING ------------------------------------------------------------------ */

static void interval_read(int values[FOCAL_EDITOR_FIELDS])
{
    wheels.shown = (unsigned char)wheels.editor.field_count;
    wheels.first = 0;
    wheels_read(values);
}

static void start_read(int values[FOCAL_EDITOR_FIELDS])
{
    wheels.first = (unsigned char)wheels.editor.field_count;
    wheels.shown = wheels.count - wheels.first;
    wheels_read(values);
}

/* OK on the last page. Stock starts the shooting from a state of its own menu: its page opens on the values
 * set here, and its own OK starts them. */
static void start_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    (void)values;
    (void)Focalized_xt3TreeHandOff(wheels.row);
}

/* Now and the waiting time, on the clock DATE/TIME chose. */
static void start_detail(const int values[FOCAL_EDITOR_FIELDS], char *out, unsigned int capacity)
{
    enum { DAY_MINUTES = 24 * 60, TEXT = 9 };
    struct Focalized_DateTime now = {0};
    const int day = !Focalized_dateTimeClock.hours_24_get || !Focalized_dateTimeClock.hours_24_get();
    int minutes, hour;
    if (capacity) out[0] = 0;
    if (capacity < TEXT) return;
    Focalized_dateTimeClock.read(&now);
    minutes = (now.hour * 60 + now.minute + values[0] * 60 + values[1]) % DAY_MINUTES;
    hour = minutes / 60;
    if (day) hour = hour % 12 ? hour % 12 : 12;
    if (hour >= 10) *out++ = (char)('0' + hour / 10);
    *out++ = (char)('0' + hour % 10);
    *out++ = ':';
    *out++ = (char)('0' + minutes % 60 / 10);
    *out++ = (char)('0' + minutes % 10);
    if (day) {
        *out++ = minutes >= DAY_MINUTES / 2 ? 'P' : 'A';
        *out++ = 'M';
    }
    *out = 0;
}

static const struct Focal_EditorPageLayout start_layout = {
    .columns = 1, .wheel_neighbors = 2, .sections = {{.fields = 2}}, .caption = FOCAL_XP4_TEXT_LATER,
    .detail_resource = FOCAL_XP4_TEXT_ESTIMATED_START, .detail = start_detail,
#ifdef FOCAL_XT3_WHEEL_LISTS
    .lists = &wheel_lists,
#endif
};
static const struct Focal_Editor start_editor = {
    .title = FOCAL_XP4_TEXT_START_WAITING, .field_count = 2, .page_layout = &start_layout,
    .separator = wheels_unit, .read = start_read, .range = wheels_range, .format = wheels_format,
    .apply = start_apply, .stepped = wheels_stepped,
};

#ifndef FOCAL_XT3_WHEEL_LISTS
/* ---- MOVIE MODE ------------------------------------------------------------------------------- */

/* The line under the wheels: what stock says of the first one's value, the frame's size in pixels. */
static void movie_detail(const int values[FOCAL_EDITOR_FIELDS], char *out, unsigned int capacity)
{
    const struct wheel *wheel = &wheels.wheel[0];
    const unsigned int raw = wheel->rows - 1u - place_of(wheel, values[0]);
    if (capacity) out[0] = 0;
    (void)Focalized_xt3ResourceText(wheel->table->resources[raw].words[DETAIL_WORD], out, capacity);
}
#endif

/* ---- Strings of digits: the instax printer's SSID, then its password --------------------------- */

extern int setp_get_string(unsigned int property, char *out, unsigned int length, unsigned int slot);
extern int setp_set_string(unsigned int property, const char *text, unsigned int slot);

enum { SSID_DIGITS = 8, PASSWORD_DIGITS = 4 };

/* `count` digits of string setting `property`; what stock's page shows for an empty one is `digit`s. */
static void digits_read(unsigned int property, unsigned int count, int digit, int values[FOCAL_EDITOR_FIELDS])
{
    char text[SSID_DIGITS + 1] = {0};
    unsigned int at;
    (void)setp_get_string(property, text, count, 0);
    for (at = 0; at < count && text[at] >= '0' && text[at] <= '9'; ++at) values[at] = text[at] - '0';
    if (at < count)
        for (at = 0; at < count; ++at) values[at] = digit;
}

static void digits_write(unsigned int property, unsigned int count, const int values[FOCAL_EDITOR_FIELDS])
{
    char text[SSID_DIGITS + 1] = {0};
    unsigned int at;
    for (at = 0; at < count; ++at) text[at] = (char)('0' + values[at]);
    (void)setp_set_string(property, text, 0);
}

static void ssid_read(int values[FOCAL_EDITOR_FIELDS])
{
    digits_read(FOCAL_XP4_WHEELS_SSID, SSID_DIGITS, 0, values);
}
static void ssid_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    digits_write(FOCAL_XP4_WHEELS_SSID, SSID_DIGITS, values);
}
static void password_read(int values[FOCAL_EDITOR_FIELDS])
{
    digits_read(FOCAL_XP4_WHEELS_PASSWORD, PASSWORD_DIGITS, 1, values);
}
static void password_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    digits_write(FOCAL_XP4_WHEELS_PASSWORD, PASSWORD_DIGITS, values);
}
static void digit_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS], int *minimum, int *maximum)
{
    (void)field;
    (void)values;
    *minimum = 0;
    *maximum = 9;
}
static void digit_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    (void)field;
    if (capacity) out[0] = 0;
    if (capacity < 2u) return;
    out[0] = (char)('0' + value);
    out[1] = 0;
}

static const struct Focal_EditorPageLayout ssid_layout = {
    .columns = 1, .wheel_neighbors = 2, .lead = "instax-", .sections = {{.fields = SSID_DIGITS}},
#ifdef FOCAL_XT3_WHEEL_LISTS
    .lists = &digit_lists,
#endif
};
static const struct Focal_EditorPageLayout password_layout = {
    .columns = 1, .wheel_neighbors = 2, .sections = {{.fields = PASSWORD_DIGITS}},
#ifdef FOCAL_XT3_WHEEL_LISTS
    .lists = &digit_lists,
#endif
};
static const struct Focal_Editor password_editor = {
    .title = FOCAL_XP4_TEXT_PASSWORD, .field_count = PASSWORD_DIGITS, .page_layout = &password_layout,
    .read = password_read, .range = digit_range, .format = digit_format, .apply = password_apply,
};
static const struct Focal_Editor ssid_editor = {
    .title = FOCAL_XP4_TEXT_SSID, .field_count = SSID_DIGITS, .page_layout = &ssid_layout, .next = &password_editor,
    .read = ssid_read, .range = digit_range, .format = digit_format, .apply = ssid_apply,
};
#endif

/* ---- The menu's editors ------------------------------------------------------------------------ */

const struct Focal_Editor *Focalized_menuEditor(FM_MenuId row)
{
    int raw;
    const struct menu_table *page = FM_StockMenu_xp4Node(row, &raw);
    if (!page || raw >= 0) return 0;
    memset(&wheels, 0, sizeof wheels);
    wheels.row = row;
    wheels.page = (unsigned char)page_of(page->property);
    if (wheels.page == WHEEL_NONE) return 0;
#ifdef FOCAL_XP4_WHEELS_FOCAL_LENGTH
    if (wheels.page == WHEEL_SSID) return &ssid_editor;
#endif
    if (wheels.page == WHEEL_DATE_TIME) {
        const struct menu_table *format = (const struct menu_table *)(uintptr_t)page->rows[0].child;
        wheels.editor = Focalized_Editor_dateTime;
        wheels.layout.columns = 1;
        wheels.layout.wheel_neighbors = 2;
        wheels.layout.sections[0].fields = (unsigned char)wheels.editor.field_count;
        wheels.editor.page_layout = &wheels.layout;
#ifdef FOCAL_XT3_WHEEL_LISTS
        {
            /* The date format stands first, then the date, the time and its 24H. */
            static const unsigned char groups[] = {0, 1, 1, 1, 2, 2, 3};
            memcpy(wheels.editor.group_index, groups, sizeof groups);
            wheels.layout.lists = &date_lists;
        }
#endif
        if (format && format->resources) wheels.editor.title = format->resources[0].words[TITLE_WORD];
        return &wheels.editor;
    }
    return wheels_open(page);
}

/* The rows behind the page read their values again. The rates of FULL HD HIGH SPEED REC were opened from its
 * list, which has been answered with them: that closes too. */
void Focalized_menuEditorApplied(FM_MenuId row)
{
    (void)row;
    if (wheels.page == WHEEL_HIGH_SPEED) Focalized_MenuStack_backThrough();
    FM_MenuChanged_emit();
}
