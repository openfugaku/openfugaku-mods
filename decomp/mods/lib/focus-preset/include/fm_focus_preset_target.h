#ifndef FM_FOCUS_PRESET_TARGET_H
#define FM_FOCUS_PRESET_TARGET_H

/* The target in effect: the preset, or the live hyperfocal distance while
 * that is chosen. 1, or 0 with *target untouched while the lens optics are
 * unavailable. */
int snap_current_target(int *target);
/* Its caption; out has 8 bytes. Null while the body cannot name it. */
const char *snap_target_text(int target, char *out);

#endif
