#ifndef FM_DEBUG_SWITCH_H
#define FM_DEBUG_SWITCH_H
/* The user's switch for the network, off until they turn it on in the camera's
 * menu. B:\FFDB\XH2WIFI.SW keeps it: "on" and a line end, or anything else, or no
 * file, for off. It takes effect at once. On that cannot be read back from the SD card
 * is taken back there too; off lasts until the next start in any case. The menu shows on
 * when the SD card has it or may have it, so that the user can choose again. */
#include <stdint.h>

/* The UI task's start: what the SD card has. */
void FM_DebugSwitch_load(void);
/* UI task: every event, and between events. */
void FM_DebugSwitch_event(uint32_t id, uint32_t ticks);
void FM_DebugSwitch_save(uint32_t ticks);

/* UI task, for the menu; both return at once. */
int FM_DebugSwitch_shown(void);
void FM_DebugSwitch_set(int on);

/* Any task: whether the network may be on, how often the switch has gone off since
 * the start, and how often it has been set, also to what it was. */
int FM_DebugSwitch_on(void);
uint32_t FM_DebugSwitch_offs(void);
uint32_t FM_DebugSwitch_settings(void);
#endif
