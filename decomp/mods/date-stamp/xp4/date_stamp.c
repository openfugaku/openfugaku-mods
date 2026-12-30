/* DATE STAMP on the X-Processor 4 (X-T3 5.11): the X70 mod's seven-segment date or time from the camera clock, imprinted in a
 * bottom corner of the main still (../stamp.c through ../xpp/stamp_regs.c) as lib/still-passes/xpp's last pass (order 900,
 * XPP_STILL_PASS_STAMP), in burst too, as on the X70. The pass is the X-T20 port's (../xpp/date_stamp.c); the rows are
 * menu.c's.
 *   - Clock: calendar_read 0x010a7770 (fields year % 100, month, day, hour, minute, second, time zone applied). Its
 *     lock is an IRQ-masking spinlock around a six-byte copy (0x010a80fc): no wait, no nesting, safe on the begin
 *     handler's task.
 *   - With FILM BORDERS on the card the stamp sits inside the frame (the weak film_borders_insets), as on the X70.
 *   - Settings: FUJIMOD/SETTINGS.JSN section "date-stamp", the X70's codec ({"on": "on", "style": orange | white |
 *     yellow, "format": year-month-day | day-month-year | month-day-year | time, "corner": right | left}, defaults
 *     omitted).
 *   - C1-C7 carry the four values as four lib/custom-setting-extras values under the X70's C1-C7 keys (date_stamp_on,
 *     date_stamp_style, date_stamp_format, date_stamp_corner).
 */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
/* C1-C7 carry the values where the body links lib/custom-setting-extras (the X-T3); a body without located custom
 * banks (the X-S10) keeps them in SETTINGS.JSN only. */
#if __has_include("fm_custom_extra.h")
#include "fm_custom_extra.h"
#define FM_CUSTOM_EXTRAS 1
#endif
#include "../stamp.h"
#include "date_stamp_xp4.h"


volatile int date_stamp_on, date_stamp_style, date_stamp_format, date_stamp_corner;
/* Last request, for the checks: status 0 drawn, 1 geometry refused, 2 clock invalid, 3 setting out of range. */
volatile unsigned int date_stamp_shots, date_stamp_last_status;
struct stamp_box date_stamp_last_box;

#include "../settings.h"

/* ---- The rows' access (menu.c). Before the card's section is read a choice would be overwritten by it. ---- */
static volatile int *field_value(unsigned int field)
{
    switch (field) {
    case DATE_STAMP_STYLE: return &date_stamp_style;
    case DATE_STAMP_FORMAT: return &date_stamp_format;
    case DATE_STAMP_CORNER: return &date_stamp_corner;
    default: return &date_stamp_on;
    }
}
unsigned int date_stamp_count(unsigned int field)
{
    switch (field) {
    case DATE_STAMP_STYLE: return STAMP_STYLES;
    case DATE_STAMP_FORMAT: return STAMP_FORMATS;
    case DATE_STAMP_CORNER: return STAMP_CORNERS;
    default: return 2;
    }
}
unsigned int date_stamp_get(unsigned int field)
{
    return (unsigned int)*field_value(field);
}
void date_stamp_set(unsigned int field, unsigned int index)
{
    if (field >= DATE_STAMP_FIELDS || index >= date_stamp_count(field) || !x70_settings_loaded(&date_stamp_settings) ||
        (int)index == *field_value(field))
        return;
    *field_value(field) = (int)index;
    FM_NativeSettingsRequestSave(&date_stamp_settings, 0);
}

#ifdef FM_CUSTOM_EXTRAS
/* ---- C1-C7 carry the four values under the X70's keys (lib/custom-setting-extras). ---- */
static void extra_store(volatile int *field, unsigned int count, int value)
{
    if (value < 0 || (unsigned int)value >= count || value == *field)
        return;
    *field = value;
    FM_NativeSettingsRequestSave(&date_stamp_settings, 0);
}
#define DATE_STAMP_EXTRA(name, field, count, fallback) \
    static int name##_get(void) { return field; } \
    static void name##_set(int value) { extra_store(&field, count, value); } \
    static const struct FM_CustomExtra name##_extra = {#name, fallback, name##_get, name##_set}; \
    FM_CUSTOM_EXTRA_ENROLL(name##_extra)
DATE_STAMP_EXTRA(date_stamp_on, date_stamp_on, 2, 0);
DATE_STAMP_EXTRA(date_stamp_style, date_stamp_style, STAMP_STYLES, 0);
DATE_STAMP_EXTRA(date_stamp_format, date_stamp_format, STAMP_FORMATS, 0);
DATE_STAMP_EXTRA(date_stamp_corner, date_stamp_corner, STAMP_CORNERS, 0);
#endif
