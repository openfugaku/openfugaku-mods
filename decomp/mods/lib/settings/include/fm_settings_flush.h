#ifndef FM_SETTINGS_FLUSH_H
#define FM_SETTINGS_FLUSH_H

/* Finishing a pending save before the camera restarts or powers off
 * (X-Processor 5). */
enum FM_SettingsFlushReason { FM_SETTINGS_FLUSH_RESTART, FM_SETTINGS_FLUSH_POWER_OFF };

/* Never blocks. Positive while a save is pending: a save may then start in any
 * camera mode for a while, so call again later. 0 when nothing is left. A save
 * that failed meanwhile is reported once, as a negative value; the next call
 * returns 0. */
int FM_NativeSettingsFlush(enum FM_SettingsFlushReason reason);
/* Stop waiting: a save that is still pending waits for shooting mode again. */
void FM_NativeSettingsEndFlush(void);

#endif
