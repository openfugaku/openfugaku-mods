#ifndef FOCALIZED_MENU_EDITOR_H
#define FOCALIZED_MENU_EDITOR_H

/* A row's value editor. The body answers which editor a row opens; the
 * menu only shows its fields and applies them. */

#include "fm_menu.h"

struct Focal_Editor;

/* The editor row "row" opens, or 0 when it opens none. */
const struct Focal_Editor *Focalized_menuEditor(FM_MenuId row);
/* An accepted editor wrote stock settings: refresh what stock derives from
 * them while it stays in REC. */
void Focalized_menuEditorApplied(FM_MenuId row);

#endif
