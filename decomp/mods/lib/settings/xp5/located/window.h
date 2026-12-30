#ifndef FM_SETTINGS_XP5_WINDOW_H
#define FM_SETTINGS_XP5_WINDOW_H

/* For the next `runs` settings runs the gate ignores the camera mode;
 * `powering_off` also accepts the operation status a stopped C_REC reads.
 * 0 runs closes the window. */
void FM_SettingsXp5_openWindow(int runs, int powering_off);

#endif
