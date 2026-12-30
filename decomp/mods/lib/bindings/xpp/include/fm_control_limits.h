#ifndef FM_CONTROL_LIMITS_H
#define FM_CONTROL_LIMITS_H

/* Room the menus reserve for the controls' rows on X-Processor Pro bodies and the X-T3
 * (include/fm_control_limits.h). Each option of each row takes a slot of the
 * menu engine's value pool. core/control_rows.c checks the numbers against
 * the generated control catalog. */
#ifdef FM_XT20_STOCK_MENU
/* The dials and levers are on a page of their own, after stock's FUNCTION (Fn)
 * SETTING; the Q button ends the list. */
#define FM_CONTROL_LIST_TITLE "DIAL SETTING"
#define FM_CONTROL_BUTTON_ROWS 1
#define FM_CONTROL_PAGE_ROWS 21
/* FM_CONTROL_PAGES has a bit for each row that has positions. The other rows
 * are the command dials, their presses and Q. */
#ifdef XPP_CONTROLS_XE3
/* EV, shutter, focus mode and AUTO. */
#define FM_CONTROL_ROWS 9
#define FM_CONTROL_LIST_ROWS 8
#define FM_CONTROL_PAGES 240
#else
/* EV, drive, shutter, AUTO and focus mode. */
#define FM_CONTROL_ROWS 10
#define FM_CONTROL_LIST_ROWS 9
#define FM_CONTROL_PAGES 481
#endif
#define FM_CONTROL_OPTIONS 48
#define FM_CONTROL_VALUES 28
#elif defined(XP4_TARGET)
/* The longest value list is the shutter speeds', the longest page the ISO dial's. */
#define FM_CONTROL_ROWS 20
#define FM_CONTROL_PAGE_ROWS 23
/* The last six rows have positions: EV, ISO, shutter, metering, focus mode and drive. */
#define FM_CONTROL_PAGES 1032192
#define FM_CONTROL_OPTIONS 32
#define FM_CONTROL_VALUES 69
#else
#define FM_CONTROL_ROWS 13
#define FM_CONTROL_PAGE_ROWS 21
#define FM_CONTROL_OPTIONS 28
#define FM_CONTROL_VALUES 28
#endif

#endif
