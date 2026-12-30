#ifndef FM_DEBUG_FILES_H
#define FM_DEBUG_FILES_H
/* Every change the agent makes to the SD card goes through here: one that is under way
 * while the camera turns off can hang it (seen with af-tune's status file). */
#include <stdint.h>

/* As FM_DebugPlatform_fileWrite and fileDelete. After the power key they change nothing
 * and return FM_DEBUG_FILE_ERROR. */
int FM_DebugFiles_write(const char *path, const void *buffer, uint32_t bytes);
int FM_DebugFiles_delete(const char *path);
/* UI task, at the camera's power key, before stock acts on it: none begins any more in
 * this start. One that another task has begun may end first, for 2 s at most. */
void FM_DebugFiles_powerOff(void);
int FM_DebugFiles_poweringOff(void);
#endif
