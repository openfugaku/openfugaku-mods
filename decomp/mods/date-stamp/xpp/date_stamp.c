/* DATE STAMP on the X-Processor Pro: the X70 mod's seven-segment date or time from the camera clock,
 * imprinted in a bottom corner of the main still (date-stamp: date_stamp.c, the renderer
 * ../stamp.c), as lib/still-passes/xpp's last decoration (the X70's stamp pass, order 900).
 *   - Menu: DATE STAMP with STAMP (OFF / ON), STYLE (ORANGE LED / WHITE / YELLOW),
 *     FORMAT ('YY MM DD / DD MM 'YY / MM DD 'YY / TIME) and CORNER (BOTTOM RIGHT / BOTTOM LEFT).
 *     The X-E3 opens this page from I.Q. The donors use menu-order's layout. Kept on the card: SETTINGS.JSN section
 *     "date-stamp", the X70's codec ({"on": "on", "style": orange | white | yellow, "format": year-month-day |
 *     day-month-year | month-day-year | time, "corner": right | left}, defaults omitted). With FILM BORDERS on the card (film-borders/xpp)
 *     the stamp sits inside the frame (film_borders_insets), as on the X70.
 *   - Clock: calendar_read takes a short SMP spinlock with IRQ masked and copies six cached fields:
 *     year % 100, month, day, hour, minute and second. It applies the selected time zone without a device request.
 *   - The X70 wrote through the uncached alias; this body's alias is read-only (X-T20 MMU), so the window is
 *     cleaned+invalidated before drawing and the stamp's rows cleaned after.
 *   - Plane order: X70 words (XPP_STILL_CANONICAL).
 */
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#endif
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "../stamp.h"

#pragma GCC target("general-regs-only")

extern struct xpp_menu_list ui_shooting_menu_node;

#define DATE_STAMP_KEY 0x158

volatile int date_stamp_on, date_stamp_style, date_stamp_format, date_stamp_corner;
/* Last request, for the checks: status 0 drawn, 1 geometry refused, 2 clock invalid, 3 setting out of range. */
volatile unsigned int date_stamp_shots, date_stamp_last_status;
struct stamp_box date_stamp_last_box;

#include "../settings.h"

/* ---- Menus: DATE STAMP and its four controls. ---- */
static const struct xpp_menu_text on_labels[2] = {
    {XPP_MENU_TEXT_MAGIC, "OFF"}, {XPP_MENU_TEXT_MAGIC, "ON"},
};
#if defined(XPP_DATE_STAMP_GROUPED_MENU) || defined(XPP_DATE_STAMP_NATIVE_PAGE)
static unsigned int DateStamp_summaryValue(const struct xpp_menu_item *item)
{
    (void)item;
    return XPP_MENU_TEXT_WORD(on_labels[date_stamp_on == 1]);
}
static const struct xpp_menu_page date_stamp_page = {.title = "DATE STAMP"};
#endif
#ifdef XPP_DATE_STAMP_GROUPED_MENU
#define STAMP_ENABLE_LABEL "DATE STAMP"
#define STAMP_COLOR_LABEL "COLOR"
#define STAMP_FORMAT_LABEL "FORMAT"
#define STAMP_POSITION_LABEL "POSITION"
enum { STAMP_COLOR_CHOICES = 2 };
static const struct xpp_menu_text style_labels[STAMP_STYLES] = {
    {XPP_MENU_TEXT_MAGIC, "ORANGE"}, {XPP_MENU_TEXT_MAGIC, "WHITE"}, {XPP_MENU_TEXT_MAGIC, "YELLOW"},
};
static const char *const format_labels[STAMP_FORMATS] = {"'24 11 18", "18 11 '24", "11 18 '24", "14:30"};
X70_MENU_ITEM(date_stamp_item, PAGE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(date_stamp),
#endif
    .key = DATE_STAMP_KEY - 1, .label = "DATE STAMP", .page = &date_stamp_page,
    .value_resource_fn = DateStamp_summaryValue,
};
#else
#define STAMP_ENABLE_LABEL "STAMP"
#define STAMP_COLOR_LABEL "STAMP STYLE"
#define STAMP_FORMAT_LABEL "STAMP FORMAT"
#define STAMP_POSITION_LABEL "CORNER"
enum { STAMP_COLOR_CHOICES = STAMP_STYLES };
static const struct xpp_menu_text style_labels[STAMP_STYLES] = {
    {XPP_MENU_TEXT_MAGIC, "ORANGE LED"}, {XPP_MENU_TEXT_MAGIC, "WHITE"}, {XPP_MENU_TEXT_MAGIC, "YELLOW"},
};
static const char *const format_labels[STAMP_FORMATS] = {"'YY MM DD", "DD MM 'YY", "MM DD 'YY", "TIME"};
#endif
#ifdef XPP_DATE_STAMP_NATIVE_PAGE
/* The standalone page acquires its native I.Q. parent through the opener. */
X70_MENU_ITEM(date_stamp_page_item, PAGE) = {
    .key = DATE_STAMP_KEY - 1, .label = "DATE STAMP", .page = &date_stamp_page,
};
X70_MENU_ITEM(date_stamp_item, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = 0x16au, .label = "DATE STAMP",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_DATE_STAMP_AFTER_KEY),
    .open_page = &date_stamp_page_item, .value_resource_fn = DateStamp_summaryValue,
};
#define STAMP_ITEM_PARENT .parent_item = &date_stamp_page_item
#else
#define STAMP_ITEM_PARENT .parent = &ui_shooting_menu_node
#endif
static const char *const corner_labels[STAMP_CORNERS] = {"BOTTOM RIGHT", "BOTTOM LEFT"};
extern const struct xpp_menu_item date_stamp_on_item, date_stamp_style_item, date_stamp_format_item,
    date_stamp_corner_item;
#ifdef XPP_RECIPES_FILES
#include "fm_custom_setting.h"

static const char *const FM_DateStamp_recipeModes[] = {"OFF", "ON"};
static const char *const FM_DateStamp_recipeColors[] = {"ORANGE", "WHITE", "YELLOW"};
static const struct FM_CustomValue FM_DateStamp_recipeValues[] = {
    {"DATE STAMP", "STAMP", FM_DateStamp_recipeModes, &date_stamp_on_item},
    {"COLOR", "COLOR", FM_DateStamp_recipeColors, &date_stamp_style_item},
    {"FORMAT", "FORMAT", format_labels, &date_stamp_format_item},
    {"CORNER", "CORNER", corner_labels, &date_stamp_corner_item},
};
FM_CUSTOM_SETTING(date_stamp) = {
    .values = FM_DateStamp_recipeValues, .current = custom_current, .apply = custom_apply,
};
#endif
static volatile int *setting(const struct xpp_menu_item *item)
{
    if (item == &date_stamp_style_item) return &date_stamp_style;
    if (item == &date_stamp_format_item) return &date_stamp_format;
    if (item == &date_stamp_corner_item) return &date_stamp_corner;
    return &date_stamp_on;
}
static unsigned int count(const struct xpp_menu_item *item)
{
    if (item == &date_stamp_style_item) return STAMP_COLOR_CHOICES;
    if (item == &date_stamp_format_item) return STAMP_FORMATS;
    if (item == &date_stamp_corner_item) return STAMP_CORNERS;
    return 2;
}
static const char *label(const struct xpp_menu_item *item, unsigned int index)
{
    if (index >= count(item)) return "";
    if (item == &date_stamp_style_item) return style_labels[index].text;
    if (item == &date_stamp_format_item) return format_labels[index];
    if (item == &date_stamp_corner_item) return corner_labels[index];
    return on_labels[index].text;
}
static int current(const struct xpp_menu_item *item)
{
    return *setting(item);
}
/* Before the card's section is read a choice would be overwritten by it. */
static int allowed(const struct xpp_menu_item *item, unsigned int index)
{
    return x70_settings_loaded(&date_stamp_settings) && index < count(item);
}
static void apply_choice(const struct xpp_menu_item *item, unsigned int index)
{
    if (allowed(item, index)) {
        *setting(item) = (int)index;
        FM_NativeSettingsRequestSave(&date_stamp_settings, 0);
    }
}
static const struct xpp_menu_choices choices = {count, label, current, apply_choice, allowed};

#ifdef XPP_DATE_STAMP_GROUPED_MENU
static int saved_color;
static void DateStamp_checkpointColor(const struct xpp_menu_item *item)
{
    (void)item;
    saved_color = date_stamp_style;
}
static void DateStamp_restoreColor(const struct xpp_menu_item *item)
{
    (void)item;
    if (date_stamp_style != saved_color) {
        date_stamp_style = saved_color;
        FM_NativeSettingsRequestSave(&date_stamp_settings, 0);
    }
}
static unsigned int DateStamp_colorValue(const struct xpp_menu_item *item)
{
    (void)item;
    return date_stamp_style == STAMP_YELLOW ? XPP_MENU_TEXT_WORD(style_labels[STAMP_YELLOW]) : 0;
}
/* Row zero is stock's opening preview for the previously saved YELLOW. */
static void DateStamp_previewColor(const struct xpp_menu_item *item, unsigned int index)
{
    if (index || date_stamp_style != STAMP_YELLOW)
        apply_choice(item, index);
}
static void DateStamp_commitColor(const struct xpp_menu_item *item, unsigned int index)
{
    if (date_stamp_style == STAMP_YELLOW)
        apply_choice(item, index);
}
static const struct xpp_menu_choices color_choices = {
    count, label, current, DateStamp_previewColor, allowed,
    DateStamp_checkpointColor, DateStamp_restoreColor, DateStamp_commitColor,
};
#endif
X70_MENU_ITEM(date_stamp_on_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(date_stamp),
#endif
    STAMP_ITEM_PARENT, .key = DATE_STAMP_KEY, .label = STAMP_ENABLE_LABEL,
    .dynamic_choices = &choices, .choice_capacity = 2,
};
#ifdef FM_XT20_STOCK_MENU
static XPP_MENU_TEXT(date_stamp_color_title, "DATE STAMP COLOR");
#endif
X70_MENU_ITEM(date_stamp_style_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .assignment_title_resource = XPP_MENU_TEXT_WORD(date_stamp_color_title),
    .icon_resource = FM_STOCK_ICON(date_stamp),
#endif
    STAMP_ITEM_PARENT, .key = DATE_STAMP_KEY + 1, .label = STAMP_COLOR_LABEL,
#ifdef XPP_DATE_STAMP_GROUPED_MENU
    .dynamic_choices = &color_choices, .value_resource_fn = DateStamp_colorValue,
#else
    .dynamic_choices = &choices,
#endif
    .choice_capacity = STAMP_COLOR_CHOICES,
};
#ifdef FM_XT20_STOCK_MENU
static XPP_MENU_TEXT(date_stamp_format_title, "DATE STAMP FORMAT");
#endif
X70_MENU_ITEM(date_stamp_format_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .assignment_title_resource = XPP_MENU_TEXT_WORD(date_stamp_format_title),
    .icon_resource = FM_STOCK_ICON(date_stamp),
#endif
    STAMP_ITEM_PARENT, .key = DATE_STAMP_KEY + 2, .label = STAMP_FORMAT_LABEL,
    .dynamic_choices = &choices, .choice_capacity = STAMP_FORMATS,
};
#ifdef FM_XT20_STOCK_MENU
static XPP_MENU_TEXT(date_stamp_position_title, "DATE STAMP POSITION");
#endif
X70_MENU_ITEM(date_stamp_corner_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .assignment_title_resource = XPP_MENU_TEXT_WORD(date_stamp_position_title),
    .icon_resource = FM_STOCK_ICON(date_stamp),
#endif
    STAMP_ITEM_PARENT, .key = DATE_STAMP_KEY + 3, .label = STAMP_POSITION_LABEL,
    .dynamic_choices = &choices, .choice_capacity = STAMP_CORNERS,
};
