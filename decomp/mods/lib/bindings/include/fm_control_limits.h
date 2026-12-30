#ifndef FM_CONTROL_LIMITS_H
#define FM_CONTROL_LIMITS_H

/* Room the menus reserve for the controls' rows on EXR II bodies: the most
 * controls, the most functions a control lists, the most values a position
 * lists, and the rows of a control's page (its function and one for each
 * position). A menu declaration reads these numbers before the generated
 * control catalog exists, so they are written here; core/control_rows.c checks them against the catalog. */
#define FM_CONTROL_ROWS 11
#define FM_CONTROL_OPTIONS 64
#define FM_CONTROL_VALUES 64
#define FM_CONTROL_PAGE_ROWS 21
/* FUNCTION (Fn) SETTING offers QUICK MENU on these bodies: the binding core
 * reads which function stock gave an Fn button. */
#define FM_CONTROL_FN_QUICK_MENU 1

#endif
