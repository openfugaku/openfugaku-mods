#ifndef XPP_FOCAL_FN_SETTING_H
#define XPP_FOCAL_FN_SETTING_H

/* X-T20 FUNCTION (Fn) SETTING's page (stock menu table 348): the shared Fn
 * page draws it with this body's diagram. */
#include "fm_id.h"

/* Whether `page` is the section the Fn button list is listed on, and whether
 * `row` is one of its eight buttons. */
int FM_XppFocal_fnButtonsPage(FM_MenuId page);
/* A row the page lists after stock's, or FM_MENU_NONE. */
FM_MenuId FM_XppMenu_addedRow(FM_MenuId page, unsigned int index);
int FM_XppFocal_fnButtonRow(FM_MenuId row);

#endif
