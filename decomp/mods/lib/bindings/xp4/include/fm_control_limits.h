#ifndef FM_CONTROL_LIMITS_H
#define FM_CONTROL_LIMITS_H

/* Room the menus reserve for the controls' rows on X-Processor 4 bodies
 * (include/fm_control_limits.h). Neither control has positions.
 *
 * The longest list is a button's: DEFAULT, SNAP FOCUS, HALATION, HALATION COLOR, HALATION SIZE, then the commands
 * that mods declare for a control (SET HYPERFOCAL, RAW VIEW ASSIST on the X-S10). A card without the mods behind some of them (X-T4 2.12: decomp/mods/fujimod.json omitted.xt4-212)
 * lists fewer. A list longer than the capacity shows no choices and sets the menu engine's too-many status, so an
 * undersized capacity fails visibly. Grow it, and a target's XPP_MENU_VALUE_POOL when it needs more, when a card
 * offers other actions. */
#define FM_CONTROL_ROWS 2
#define FM_CONTROL_OPTIONS 10
#define FM_CONTROL_VALUES 1
#define FM_CONTROL_PAGE_ROWS 0

#endif
