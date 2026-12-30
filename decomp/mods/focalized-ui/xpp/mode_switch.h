#ifndef FM_XPP_FOCAL_MODE_SWITCH_H
#define FM_XPP_FOCAL_MODE_SWITCH_H

enum FM_XppFocal_ModeSwitch { FM_XPP_MODE_SWITCH_WAIT, FM_XPP_MODE_SWITCH_STARTED };

/* Ask stock to change its open menu to `mode` (REC or SETUP_REC), as its own tab list does.
 * WAIT: stock cannot leave its mode now (a shot, a setting still being applied); ask again. */
enum FM_XppFocal_ModeSwitch FM_XppFocal_modeSwitch(unsigned int mode);

#endif
