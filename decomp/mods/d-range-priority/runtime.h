#ifndef D_RANGE_PRIORITY_RUNTIME_H
#define D_RANGE_PRIORITY_RUNTIME_H
#include "priority.h"
#include "x70_settings.h"
extern struct priority_state d_range_priority;
extern struct x70_settings_file d_range_priority_settings;
void d_range_priority_refresh(void);
/* UI task: apply the mode the first load of a boot decoded. */
void d_range_priority_restore(void);
/* UI task: change to a mode read from another card (storage.c). */
void d_range_priority_select_loaded(int mode);
extern volatile int d_range_priority_target;
int d_range_priority_storage_start(void);
extern volatile unsigned int d_range_priority_restore_pending;
extern int d_range_priority_restore_status;
extern unsigned int d_range_priority_ready;
#endif
