#ifndef FM_SETTING_APPLIED_H
#define FM_SETTING_APPLIED_H

#include "fm_event.h"

/* Stock applied a setting through ui_apply_setting (EXR II). Delivered on the
 * UI task after the profile value is stored; value is that current profile
 * value. A subscriber records what it needs and schedules work for anything
 * that reads the SD card or runs a heavier stock service. */
struct FM_SettingApplied {
    unsigned int setting;
    int value;
};
FM_EVENT(FM_SettingApplied, FM_EVENT_TASK, "emitter locks", 0, 0);

#endif
