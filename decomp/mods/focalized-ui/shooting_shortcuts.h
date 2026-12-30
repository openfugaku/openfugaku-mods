#ifndef FOCALIZED_SHOOTING_SHORTCUTS_H
#define FOCALIZED_SHOOTING_SHORTCUTS_H

#include "fm_menu.h"

struct Focalized_MenuLivePickerBody;
struct Focal_PickerOption;
int Focalized_openShootingPicker(FM_MenuId value);
const struct Focalized_MenuLivePickerBody *Focalized_shootingPicker(FM_MenuId value);
extern const struct Focalized_MenuLivePickerBody Focalized_drivePicker;
/* A stock DRIVE mode's name and artwork; 0 for a mod's mode. */
int Focalized_driveModeOption(unsigned int key, struct Focal_PickerOption *out);
int Focalized_openFnHold(unsigned int event);
void Focalized_openDriveShortcut(void);
int Focalized_postRecordShortcut(int role);
int Focalized_postRecordFnCycle(int role);

#endif
