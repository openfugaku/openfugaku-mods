#ifndef FM_FOCAL_HOST_TOUCH_H
#define FM_FOCAL_HOST_TOUCH_H

/* The Focal host's touch input: one
 * reader of the panel's reports, turned into finger reports for the toolkit's
 * touch frames. A generation or body without a panel
 * (FM_FOCAL_CAPABILITY_TOUCH) delivers none. A contact belongs to whoever has
 * the capture open when it begins, until it lifts. */

struct Focal_Event;

/* Step. Open: skip what stock received meanwhile and cancel any gesture left
 * from before. Close: cancel the gesture at the next step; reports wait
 * unread until the next open. */
void FM_FocalHost_touchOpen(void);
void FM_FocalHost_touchClose(void);
/* Any context (the output interrupt): a step should deliver touches, because
 * reports wait, a finger is down or a cancellation is pending. */
int FM_FocalHost_touchWantsFrame(void);
/* Step: this refresh's touch frame, for the toolkit whose frame is presented
 * `periods` output periods after the next one. 1 with `event` to dispatch at
 * once (its reports are read as it is). */
int FM_FocalHost_touchFrame(unsigned int periods, struct Focal_Event *event);
/* A software touch (perf scenarios, probes) as the panel reports one: a
 * finger down at x, y while `down`, else its lift. */
void FM_FocalHost_touchSubmit(unsigned short x, unsigned short y, int down);

/* The latest two-finger contact, in screen pixels. phase: 0 idle, 1 began,
 * 2 changed, 3 ended. */
struct FM_FocalPinch {
    unsigned char active;
    unsigned char phase;
    unsigned short x0, y0;
    unsigned short x1, y1;
    unsigned int seq;
};

/* 1 when active or when an ended pinch was not reported yet, 0 when idle or
 * where the panel reports one contact. */
int FM_FocalHost_pinch(struct FM_FocalPinch *out);

#endif
