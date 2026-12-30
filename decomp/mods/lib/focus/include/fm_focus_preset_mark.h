#ifndef FM_FOCUS_PRESET_MARK_H
#define FM_FOCUS_PRESET_MARK_H

/* The preset's mark on the shooting display: a badge with the distance above
 * stock's MF badge, and a triangle under stock's distance bar. */
enum FM_FocusPresetMarkState {
    FM_FocusPresetMark_ARMED,           /* outlined */
    FM_FocusPresetMark_FIRED,           /* filled: the lens was sent */
    FM_FocusPresetMark_BLOCKED,         /* red: the move was refused */
};
struct FM_FocusPresetMark {
    unsigned int state;
    const char *label;                  /* drawn as it is, with no triangle; 0: name target */
    int target, hyperfocal;
};
/* Ask wanted on every drawing of the shooting display, on the display task.
 * It fills mark, or answers 0 to draw nothing. The mark shows only while
 * stock's MF distance bar does. Call once while starting. */
void FM_FocusPresetMark_start(int (*wanted)(struct FM_FocusPresetMark *mark));

#endif
