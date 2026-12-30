#ifndef FM_DRIVE_MODE_RECORDS_H
#define FM_DRIVE_MODE_RECORDS_H

/* A drive mode's setting page as rows of stock's own BKT SETTING page, on a
 * body whose menus list records instead of the declared tree. The rows show and
 * apply the feature's declared actions. FM_DRIVE_MODE_RECORDS is defined there;
 * other bodies take the feature's FM_MENU declarations. */
#if defined(A7_CARD_TARGET)
#define FM_DRIVE_MODE_RECORDS 1
#include "x70_menu.h"
#include "xpp_menu_entries.h"

/* The choices of a declared action, by its name. */
struct FM_ActionRecord {
    struct xpp_menu_choices choices;
    const char *action;
    int (*shown)(void);                     /* or 0: always */
};
unsigned int FM_ActionRecord_count(const struct x70_menu_item *item);
const char *FM_ActionRecord_label(const struct x70_menu_item *item, unsigned int index);
int FM_ActionRecord_current(const struct x70_menu_item *item);
void FM_ActionRecord_apply(const struct x70_menu_item *item, unsigned int index);
int FM_ActionRecord_visible(const struct x70_menu_item *item);
/* The registered mode's icon, as BKT SELECT shows it. */
unsigned int FM_DriveModeRecord_icon(const struct x70_menu_item *item);

/* A mode's page, and row `row` of the BKT SETTING page, after stock's rows,
 * that opens it. */
#define FM_DRIVE_MODE_PAGE_ITEM(record, title_text) \
    static const struct x70_menu_page record##_page = {.title = title_text}; \
    X70_MENU_ITEM(record, PAGE) = {.label = title_text, .page = &record##_page}
#define FM_DRIVE_MODE_PAGE_RECORD(record, row, title_text) \
    FM_DRIVE_MODE_PAGE_ITEM(record, title_text); \
    FM_DRIVE_MODE_PAGE_OPENER(record, row, title_text)
#define FM_DRIVE_MODE_PAGE_OPENER(record, row, title_text) \
    X70_MENU_ITEM(record##_opener, PAGE) = { \
        .parent = &(const struct xpp_menu_list){XPP_MENU_SETUP_BKT}, .key = (row), \
        .label = title_text, .open_page = &record, \
        .icon_resource_fn = FM_DriveModeRecord_icon, \
        .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q}

/* The registered continuous mode's icon. */
unsigned int FM_DriveModeRecord_continuousIcon(const struct x70_menu_item *item);
/* Stock's FILM SIMULATION BKT row of that page, as records.c checks for its body. */
#define FM_DRIVE_MODE_FILM_ROW 3u
/* A mode's one setting, as row `row` of the BKT SETTING page itself, after that one. */
#define FM_DRIVE_MODE_VALUE_RECORD(record, row, title, action_name, limit) \
    static const struct FM_ActionRecord record##_action = { \
        {FM_ActionRecord_count, FM_ActionRecord_label, FM_ActionRecord_current, \
         FM_ActionRecord_apply, 0}, #action_name, 0}; \
    X70_MENU_ITEM(record, VALUE) = { \
        .parent = &(const struct xpp_menu_list){XPP_MENU_SETUP_BKT}, .key = (row), .label = title, \
        .dynamic_choices = &record##_action.choices, .choice_capacity = (limit), \
        .icon_resource_fn = FM_DriveModeRecord_continuousIcon, \
        .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(FM_DRIVE_MODE_FILM_ROW)}

/* FOCUS BKT SETTING lies in this library, because more than one feature has rows
 * there: focus-bkt, which opens it, and focus-stacking. */
extern const struct x70_menu_item focus_bkt_setting_item;

/* A row of a page. `limit` is the most choices the action has. */
#define FM_DRIVE_MODE_ACTION_RECORD(record, page_record, row, title, action_name, limit, shown_when) \
    static const struct FM_ActionRecord record##_action = { \
        {FM_ActionRecord_count, FM_ActionRecord_label, FM_ActionRecord_current, \
         FM_ActionRecord_apply, 0}, #action_name, shown_when}; \
    X70_MENU_ITEM(record, VALUE) = { \
        .parent_item = &page_record, .key = (row), .label = title, \
        .dynamic_choices = &record##_action.choices, .choice_capacity = (limit), \
        .visible = FM_ActionRecord_visible, \
        .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q}
#endif
#endif
