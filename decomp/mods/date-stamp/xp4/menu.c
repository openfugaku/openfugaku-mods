/* DATE STAMP's page on the X-T3 and the X-S10: FILM EFFECTS > DATE STAMP > STAMP, STYLE, FORMAT, CORNER, as on the
 * X70 (ORDER 14 on FILM EFFECTS, rows 10-13). The same rows follow NOISE REDUCTION on EDIT/SAVE CUSTOM SETTING's slot
 * page. */
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "date_stamp_xp4.h"
#include "../stamp.h"

enum { CUSTOM_NOISE_REDUCTION_ROW = 0xd };

extern const struct x70_menu_item film_effects_item;          /* lib/film-effects xp4 */
static const struct x70_menu_page date_stamp_page = {.title = "DATE STAMP"};
X70_MENU_ITEM(date_stamp_item, PAGE) = {
    .parent_item = &film_effects_item, .key = 14, .label = "DATE STAMP", .page = &date_stamp_page,
};

static const char *const on_labels[2] = {"OFF", "ON"};
static const char *const style_labels[STAMP_STYLES] = {"ORANGE LED", "WHITE", "YELLOW"};
static const char *const format_labels[STAMP_FORMATS] = {"'YY MM DD", "DD MM 'YY", "MM DD 'YY", "TIME"};
static const char *const corner_labels[STAMP_CORNERS] = {"BOTTOM RIGHT", "BOTTOM LEFT"};

static unsigned int get_on(void) { return date_stamp_get(DATE_STAMP_ON); }
static void set_on(unsigned int index) { date_stamp_set(DATE_STAMP_ON, index); }
static unsigned int get_style(void) { return date_stamp_get(DATE_STAMP_STYLE); }
static void set_style(unsigned int index) { date_stamp_set(DATE_STAMP_STYLE, index); }
static unsigned int get_format(void) { return date_stamp_get(DATE_STAMP_FORMAT); }
static void set_format(unsigned int index) { date_stamp_set(DATE_STAMP_FORMAT, index); }
static unsigned int get_corner(void) { return date_stamp_get(DATE_STAMP_CORNER); }
static void set_corner(unsigned int index) { date_stamp_set(DATE_STAMP_CORNER, index); }

#define DATE_STAMP_ROW(order) \
    .parent_item = &date_stamp_item, .key = (order), .custom_save_after_key = XPP_MENU_SETUP_AFTER_KEY(CUSTOM_NOISE_REDUCTION_ROW)

XPP_MENU_ENTRY(date_stamp_1_on_entry, .title = "STAMP", .count = 2, .values = on_labels, .get = get_on,
               .set = set_on, DATE_STAMP_ROW(10));
XPP_MENU_ENTRY(date_stamp_2_style_entry, .title = "STYLE", .count = STAMP_STYLES, .values = style_labels,
               .get = get_style, .set = set_style, DATE_STAMP_ROW(11));
XPP_MENU_ENTRY(date_stamp_3_format_entry, .title = "FORMAT", .count = STAMP_FORMATS, .values = format_labels,
               .get = get_format, .set = set_format, DATE_STAMP_ROW(12));
XPP_MENU_ENTRY(date_stamp_4_corner_entry, .title = "CORNER", .count = STAMP_CORNERS, .values = corner_labels,
               .get = get_corner, .set = set_corner, DATE_STAMP_ROW(13));
