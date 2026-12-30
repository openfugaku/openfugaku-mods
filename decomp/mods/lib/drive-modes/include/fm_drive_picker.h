#ifndef FM_DRIVE_PICKER_H
#define FM_DRIVE_PICKER_H

#include "fm_event.h"

/* The DRIVE picker can change the camera's mode without a native menu. */
enum FM_DrivePickerPhase {
    FM_DRIVE_PICKER_OPENED,
    FM_DRIVE_PICKER_APPLIED,
    FM_DRIVE_PICKER_CLOSED,
};

struct FM_DrivePickerChanged {
    enum FM_DrivePickerPhase phase;
};

FM_EVENT(FM_DrivePickerChanged, FM_EVENT_TASK, "emitter locks", 0, 0);

#endif
