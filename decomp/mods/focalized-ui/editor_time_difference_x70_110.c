#include "target_facts.generated.h"
#include "resources.h"
#include "rows_x70_110.h"
#include "api.h"
#include "focal_editor.h"
#include "focal_list_page.h"

enum Focalized_TimeDifferenceField {
    FOCALIZED_TIME_DIFFERENCE_SIGN,
    FOCALIZED_TIME_DIFFERENCE_HOURS,
    FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS,
    FOCALIZED_TIME_DIFFERENCE_FIELD_COUNT
};

static const struct Focal_FooterHint Focalized_timeDifferenceFooterHints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_SET_CANCEL_HINTS},
};

extern const unsigned char *ov48u_time_offset_parameters;

static const char *time_difference_separator(unsigned int field)
{
    return field == FOCALIZED_TIME_DIFFERENCE_HOURS ? ":" : 0;
}

static void time_difference_copy_ascii(struct Focal_Text *out,
                                       const char *text)
{
    unsigned int index = 0;
    while (index + 1u < FOCAL_TEXT_BYTES && text[index]) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = '\0';
}

static void time_difference_append_padded(unsigned int value,
                                          unsigned int digits, char *out,
                                          unsigned int *length)
{
    char reverse[5];
    unsigned int count = 0;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof reverse);
    while (count < digits) {
        out[(*length)++] = '0';
        --digits;
    }
    while (count) out[(*length)++] = reverse[--count];
}

static int time_difference_read_zone_row(struct Focal_Row *row,
                                         unsigned int zone)
{
    const unsigned char *parameters = ov48u_time_offset_parameters;
    unsigned int offset = zone ? FOCALIZED_ZONE_DESTINATION_OFFSET : FOCALIZED_ZONE_HOME_OFFSET;
    unsigned short year_word;
    unsigned int year, month, day, hour, minute, display_hour, used = 0;
    int date_format;

    if (!parameters) return 0;
    __builtin_memcpy(&year_word, parameters + offset, sizeof year_word);
    year = year_word;
    month = parameters[offset + 2u];
    day = parameters[offset + 3u];
    hour = parameters[offset + 4u];
    minute = parameters[offset + 5u];
    if (month < 1u || month > 12u || day < 1u || day > 31u ||
        hour > 23u || minute > 59u)
        return 0;

    time_difference_copy_ascii(&row->label,
                               zone ? "DESTINATION" : "HOME");
    row->label_role = zone ? FOCAL_ASSET_DESTINATION : FOCAL_ASSET_HOME;
    date_format = ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_DATE_FORMAT], 0);
    if (date_format < 0 || date_format > 2) date_format = 0;

    if (date_format == 1) {
        time_difference_append_padded(month, 2, row->value.utf8, &used);
        row->value.utf8[used++] = '/';
        time_difference_append_padded(day, 2, row->value.utf8, &used);
        row->value.utf8[used++] = '/';
        time_difference_append_padded(year, 4, row->value.utf8, &used);
    } else if (date_format == 2) {
        time_difference_append_padded(day, 2, row->value.utf8, &used);
        row->value.utf8[used++] = '.';
        time_difference_append_padded(month, 2, row->value.utf8, &used);
        row->value.utf8[used++] = '.';
        time_difference_append_padded(year, 4, row->value.utf8, &used);
    } else {
        time_difference_append_padded(year, 4, row->value.utf8, &used);
        row->value.utf8[used++] = '.';
        time_difference_append_padded(month, 2, row->value.utf8, &used);
        row->value.utf8[used++] = '.';
        time_difference_append_padded(day, 2, row->value.utf8, &used);
    }
    display_hour = hour % 12u;
    if (!display_hour) display_hour = 12;
    row->value.utf8[used++] = ' ';
    time_difference_append_padded(display_hour, 2, row->value.utf8, &used);
    row->value.utf8[used++] = ':';
    time_difference_append_padded(minute, 2, row->value.utf8, &used);
    row->value.utf8[used++] = ' ';
    row->value.utf8[used++] = hour >= 12u ? 'P' : 'A';
    row->value.utf8[used++] = 'M';
    row->value.utf8[used] = '\0';
    return used < FOCAL_TEXT_BYTES;
}

static unsigned int time_difference_auxiliary_rows(struct Focal_Row *rows)
{
    unsigned int zone;
    if (!rows) return 0;
    __builtin_memset(rows, 0,
                     sizeof(*rows) * FOCAL_EDITOR_AUXILIARY_ROWS);
    /* X70 1.10 overlay_draw_zone_date (0x019e7060) reads HOME at +0x113e0
     * and DESTINATION at +0x113e8 through the parameter pointer aliased by
     * ov48u_time_offset_parameters (0x00c61390). */
    for (zone = 0; zone < FOCAL_EDITOR_AUXILIARY_ROWS; ++zone) {
        if (!time_difference_read_zone_row(&rows[zone], zone)) {
            __builtin_memset(rows, 0,
                             sizeof(*rows) * FOCAL_EDITOR_AUXILIARY_ROWS);
            return 0;
        }
    }
    return FOCAL_EDITOR_AUXILIARY_ROWS;
}

static void time_difference_read(int values[FOCAL_EDITOR_FIELDS])
{
    /* Stock enters LOCAL, then previews its current sign field. */
    ui_apply_setting(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_ZONE_SELECT], 1);
    ui_apply_setting(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_DIFFERENCE_SIGN], (unsigned int)ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_DIFFERENCE_SIGN], 0));
    values[FOCALIZED_TIME_DIFFERENCE_SIGN] =
        ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_DIFFERENCE_SIGN], 0);
    values[FOCALIZED_TIME_DIFFERENCE_HOURS] =
        ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_DIFFERENCE_HOURS], 0);
    /* Stock stores this field as 15-minute steps (0, 1, 2, 3). Keeping that
     * representation lets the editor advance one valid value at a time. */
    values[FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS] =
        ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS], 0);
}

static void time_difference_summary(struct Focal_Row *row)
{
    /* 0x47 chooses HOME (0) or DESTINATION (1); 0x49 is the offset's sign. */
    int zone = ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[FOCALIZED_TIME_ZONE_SELECT], 0);
    if (zone == 0)
        row->value_icon_role = FOCAL_ASSET_HOME;
    else if (zone == 1)
        row->value_icon_role = FOCAL_ASSET_DESTINATION;
}

static void time_difference_range(unsigned int field,
                                  const int values[FOCAL_EDITOR_FIELDS],
                                  int *min, int *max)
{
    (void)values;
    *min = 0;
    *max = 0;
    switch (field) {
    case FOCALIZED_TIME_DIFFERENCE_SIGN:
        *max = 1;
        break;
    case FOCALIZED_TIME_DIFFERENCE_HOURS:
        *max = 23;
        break;
    case FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS:
        *max = 3;
        break;
    default:
        break;
    }
}

static void time_difference_two_digits(unsigned int value, char *out)
{
    out[0] = (char)('0' + value / 10u);
    out[1] = (char)('0' + value % 10u);
    out[2] = '\0';
}

static void time_difference_format(unsigned int field, int value, char *out,
                                   unsigned int capacity)
{
    (void)capacity;
    out[0] = '\0';
    switch (field) {
    case FOCALIZED_TIME_DIFFERENCE_SIGN:
        if (value == 0 || value == 1) {
            out[0] = value ? '-' : '+';
            out[1] = '\0';
        }
        break;
    case FOCALIZED_TIME_DIFFERENCE_HOURS:
        if (value >= 0 && value <= 23)
            time_difference_two_digits((unsigned int)value, out);
        break;
    case FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS:
        if (value >= 0 && value <= 3)
            time_difference_two_digits((unsigned int)value * 15u, out);
        break;
    default:
        break;
    }
}

static void time_difference_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    if (values[FOCALIZED_TIME_DIFFERENCE_SIGN] < 0 ||
        values[FOCALIZED_TIME_DIFFERENCE_SIGN] > 1 ||
        values[FOCALIZED_TIME_DIFFERENCE_HOURS] < 0 ||
        values[FOCALIZED_TIME_DIFFERENCE_HOURS] > 23 ||
        values[FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS] < 0 ||
        values[FOCALIZED_TIME_DIFFERENCE_MINUTE_QUARTERS] > 3)
        return;

    for (unsigned int field = 0; field < FOCALIZED_TIME_DIFFERENCE_FIELD_COUNT; ++field)
        if (values[field] != ui_setting_get_current_profile_value_forward(Focalized_timeDifferenceSettings_x70_110[field], 0))
            ui_apply_setting(Focalized_timeDifferenceSettings_x70_110[field], (unsigned int)values[field]);
}

const struct Focal_Editor Focalized_timeDifferenceEditor_x70_110 = {
    .title = FOCALIZED_RESOURCE_TIME_DIFFERENCE_TITLE,
    .footer_hints = Focalized_timeDifferenceFooterHints,
    .footer_hint_count = sizeof Focalized_timeDifferenceFooterHints /
        sizeof Focalized_timeDifferenceFooterHints[0],
    .field_count = FOCALIZED_TIME_DIFFERENCE_FIELD_COUNT,
    .line_index = {0, 0, 0},
    .group_index = {0, 0, 0},
    .separator = time_difference_separator,
    .read_auxiliary_rows = time_difference_auxiliary_rows,
    .summary = time_difference_summary,
    .read = time_difference_read,
    .range = time_difference_range,
    .format = time_difference_format,
    .apply = time_difference_apply,
    .adjusted = time_difference_apply,
};
