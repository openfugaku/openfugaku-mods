#include "resources.h"
#include "rows_x70_110.h"
#include "api.h"
#include "direct_actions.h"
#include "focal_editor.h"
#include "x70_icons.h"
#include "menu_writes_x70_110.h"
#include "drivers/display/avout_service.h"

extern int avout_read_calendar(const struct avout_calendar_output *parameters);
extern const struct Focal_Editor Focalized_intervalStartEditor_x70_110;

static const struct Focal_FooterHint interval_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_INTERVAL_END_HINTS},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_INTERVAL_END_HINTS},
};
static const struct Focal_FooterHint start_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_INTERVAL_START_HINTS},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_INTERVAL_START_HINTS},
};

static void read_interval(int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    for (field = 0; field < 4; ++field) {
        unsigned int value = ui_setting_get_current_profile_value_forward(
            Focalized_intervalSettings_x70_110[field], 0);
        values[field] = field == FOCALIZED_INTERVAL_TIMES ?
            Focalized_intervalTimesRead_x70_110(value) : (int)value;
    }
    ui_apply_setting(Focalized_intervalSettings_x70_110[FOCALIZED_INTERVAL_HOURS], (unsigned int)values[0]);
}
static void read_start(int values[FOCAL_EDITOR_FIELDS])
{
    values[0] = ui_setting_get_current_profile_value_forward(Focalized_intervalStartSettings_x70_110[FOCALIZED_INTERVAL_START_HOURS], 0);
    values[1] = ui_setting_get_current_profile_value_forward(Focalized_intervalStartSettings_x70_110[FOCALIZED_INTERVAL_START_MINUTES], 0);
}
static void interval_range(unsigned int field,
    const int values[FOCAL_EDITOR_FIELDS], int *minimum, int *maximum)
{
    /* Stock never allows 0:00:00: with no hours or minutes, seconds start at 1. */
    *minimum = field == 3 || (field == 2 && !values[0] && !values[1]) ? 1 : 0;
    *maximum = field == 0 ? 24 : field == FOCALIZED_INTERVAL_TIMES ?
        Focalized_intervalTimesMaximum_x70_110() : values[0] == 24 ? 0 : 59;
}
static void start_range(unsigned int field,
    const int values[FOCAL_EDITOR_FIELDS], int *minimum, int *maximum)
{
    *minimum = 0;
    *maximum = field == 0 ? 24 : values[0] == 24 ? 0 : 59;
}
static const char *interval_unit(unsigned int field)
{
    static const char *const units[] = {"h", "m", "s", 0};
    return field < 4 ? units[field] : 0;
}
static const char *start_unit(unsigned int field)
{
    return field == 0 ? "h" : field == 1 ? "m" : 0;
}
static void decimal(unsigned int value, unsigned int digits, char *out,
                    unsigned int capacity)
{
    char reverse[10];
    unsigned int count = 0, used = 0;
    do { reverse[count++] = (char)('0' + value % 10u); value /= 10u; }
    while (value && count < sizeof reverse);
    while (count < digits && count < sizeof reverse) reverse[count++] = '0';
    while (count && used + 1u < capacity) out[used++] = reverse[--count];
    if (capacity) out[used] = '\0';
}
static void interval_format(unsigned int field, int value, char *out,
                            unsigned int capacity)
{
    if (field == FOCALIZED_INTERVAL_TIMES && value == 1000) {
        if (capacity) out[0] = '\0';
        return;
    }
    decimal((unsigned int)value, field == 0 ? 1 : field == 3 ? 3 : 2, out, capacity);
}
static unsigned int interval_value_vector(unsigned int field, int value)
{
    return field == FOCALIZED_INTERVAL_TIMES && value == 1000 ?
        X70_ICON_INFINITY : 0;
}
static int valid(const int *values, unsigned int count)
{
    unsigned int field;
    for (field = 0; field < count; ++field) {
        int minimum, maximum;
        if (count == 4) interval_range(field, values, &minimum, &maximum);
        else start_range(field, values, &minimum, &maximum);
        if (values[field] < minimum || values[field] > maximum) return 0;
    }
    return 1;
}
static void apply_interval(const int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    if (!valid(values, 4)) return;
    for (field = 0; field < 4; ++field) {
        unsigned int value = field == FOCALIZED_INTERVAL_TIMES ?
            Focalized_intervalTimesApply_x70_110(values[field]) : (unsigned int)values[field];
        if (value != ui_setting_get_current_profile_value_forward(
                Focalized_intervalSettings_x70_110[field], 0))
            ui_apply_setting(Focalized_intervalSettings_x70_110[field], value);
    }
}
static void apply_start(const int values[FOCAL_EDITOR_FIELDS])
{
    if (!valid(values, 2)) return;
    for (unsigned int field = 0; field < 2; ++field)
        if (values[field] != ui_setting_get_current_profile_value_forward(Focalized_intervalStartSettings_x70_110[field], 0))
            ui_apply_setting(Focalized_intervalStartSettings_x70_110[field], (unsigned int)values[field]);
}
static void estimated_start(const int values[FOCAL_EDITOR_FIELDS], char *out,
                            unsigned int capacity)
{
    struct avout_date date = {0};
    struct avout_time time = {0};
    struct avout_calendar_output output = {&date, &time};
    unsigned int minute, hour, used = 0;
    char digits[4];
    (void)avout_read_calendar(&output);
    minute = (unsigned int)time.minute + (unsigned int)values[1];
    hour = ((unsigned int)time.hour + (unsigned int)values[0] + minute / 60u) % 24u;
    decimal(hour % 12u ? hour % 12u : 12u, 1, digits, sizeof digits);
    for (unsigned int i = 0; digits[i] && used + 1 < capacity; ++i) out[used++] = digits[i];
    if (used + 1 < capacity) out[used++] = ':';
    decimal(minute % 60u, 2, digits, sizeof digits);
    for (unsigned int i = 0; digits[i] && used + 1 < capacity; ++i) out[used++] = digits[i];
    if (used + 1 < capacity) out[used++] = hour >= 12u ? 'P' : 'A';
    if (used + 1 < capacity) out[used++] = 'M';
    if (capacity) out[used] = '\0';
}

/* Artwork and headings are stock overlay_draw_category_choice_panel's
 * resources (0x019ebe54), used directly rather than traced or redrawn icons. */
static const struct Focal_EditorPageLayout interval_layout = {
    .sections = {{FOCALIZED_RESOURCE_INTERVAL_SECTION, FOCALIZED_VECTOR_INTERVAL_CLOCK, 3}, {FOCALIZED_RESOURCE_INTERVAL_COUNT_SECTION, FOCALIZED_VECTOR_INTERVAL_COUNT, 1, .centered = 1}},
    .disclosure = 1, .wheel_neighbors = 2,
};
static const struct Focal_EditorPageLayout start_layout = {
    .sections = {{.fields = 2}}, .caption = FOCALIZED_RESOURCE_INTERVAL_LATER,
    .wheel_neighbors = 2, .detail_resource = FOCALIZED_RESOURCE_INTERVAL_ESTIMATED_START, .detail = estimated_start,
};
/* START: stock's OK on its waiting-time page, by direct call. */
static int start_accepted(const int values[FOCAL_EDITOR_FIELDS])
{
    (void)values;
    return Focalized_directIntervalStart() == FOCALIZED_DIRECT_DONE;
}
const struct Focal_Editor Focalized_intervalEditor_x70_110 = {
    .title = FOCALIZED_RESOURCE_INTERVAL_TITLE, .footer_hints = interval_hints, .footer_hint_count = 2,
    .field_count = 4, .page_layout = &interval_layout,
    .next = &Focalized_intervalStartEditor_x70_110,
    .cancel = Focalized_menuCancelRecord_x70_110,
    .separator = interval_unit, .read = read_interval, .range = interval_range,
    .format = interval_format, .value_vector = interval_value_vector,
    .apply = apply_interval, .adjusted = apply_interval,
};
const struct Focal_Editor Focalized_intervalStartEditor_x70_110 = {
    .title = FOCALIZED_RESOURCE_INTERVAL_START_TITLE, .footer_hints = start_hints, .footer_hint_count = 2,
    .field_count = 2, .page_layout = &start_layout,
    .accepted = start_accepted,
    .separator = start_unit, .read = read_start, .range = start_range,
    .format = interval_format, .apply = apply_start, .adjusted = apply_start,
};
