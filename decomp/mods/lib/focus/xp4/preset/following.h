/* When an X-Processor 4 readout of the focus distance shows, and when the display is asked to draw it again. */
#ifndef FM_FOCUS_XP4_FOLLOWING_H
#define FM_FOCUS_XP4_FOLLOWING_H

/* The focus distance stock publishes for its own distance indicator (millimeters; 0 until the lens has reported
 * one), the lens focal length (0.1 mm) and the displayed F-number x 100. */
struct FM_FocusXp4Optics {
    unsigned int distance_mm, focal_tenths, f_number_100;
};

/* 1 when all three are known. */
int FM_FocusXp4_opticsKnown(const struct FM_FocusXp4Optics *optics);

/* What a drawing shows: another is asked for when this differs from the last one. `revision` counts the changes to
 * what the feature makes of a reading. Two hidden readouts are the same whatever their values. */
struct FM_FocusXp4Shown {
    unsigned int visible, revision;
    struct FM_FocusXp4Optics optics;
};
int FM_FocusXp4_shownSame(const struct FM_FocusXp4Shown *a, const struct FM_FocusXp4Shown *b);

/* What the last draw showed, and what a present was asked for. The OSD's task draws and the UI task asks, at the same
 * time on two cores. `draws` counts the start and the end of each draw's look at the values, so it is odd in between.
 * The drawing task alone writes `draws` and `drawn`, the asking task the rest.
 * FM_FocusXp4_drawBegin: before the draw reads the values. It ends the request before it: a change that comes from
 * now on may be missing in this draw, also a change back to a state asked for or drawn before.
 * FM_FocusXp4_drawEnd: the draw shows `shown`.
 * FM_FocusXp4_ask: 1 when `now` is neither on the screen nor asked for since then; it then counts as asked for. */
struct FM_FocusXp4Present {
    unsigned int draws, asked_in;
    struct FM_FocusXp4Shown drawn, asked;
};
void FM_FocusXp4_drawBegin(struct FM_FocusXp4Present *present);
void FM_FocusXp4_drawEnd(struct FM_FocusXp4Present *present, const struct FM_FocusXp4Shown *shown);
int FM_FocusXp4_ask(struct FM_FocusXp4Present *present, const struct FM_FocusXp4Shown *now);

#endif
