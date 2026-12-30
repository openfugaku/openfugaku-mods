#ifndef FM_BURST_WINDOW_H
#define FM_BURST_WINDOW_H

/* One long exposure made of the frames of a burst (README.md). Times are the
 * caller's own clock, in any unit that wraps at 32 bits. */
struct FM_BurstTiming {
    unsigned int duration;          /* the long exposure */
    unsigned int exposure;          /* one frame's */
    unsigned int inside;            /* the part of a frame's exposure that must lie in the window */
    unsigned int period;            /* the shortest time from one frame's start to the next */
    unsigned int first_period;      /* the same after the first frame, or 0: as `period` */
};

struct FM_BurstWindow {
    struct FM_BurstTiming timing;
    unsigned int *starts;           /* the caller's; the last `capacity` starts */
    unsigned int capacity;
    unsigned int first;             /* the first frame's start */
    volatile unsigned int opened;   /* frames started; written after their start */
};

/* How long a burst may stay silent, in ms: before its first frame, before its
 * next one, and with frames still to be finished. */
enum { FM_BURST_START_LIMIT_MS = 3000, FM_BURST_NEXT_LIMIT_MS = 3000, FM_BURST_DRAIN_LIMIT_MS = 10000 };

void FM_BurstWindow_begin(struct FM_BurstWindow *window, const struct FM_BurstTiming *timing,
                          unsigned int *starts, unsigned int capacity);

/* A frame started. With a first_period, a second frame that comes later than that
 * moves the window's start: the camera focused after it had opened the first. */
void FM_BurstWindow_open(struct FM_BurstWindow *window, unsigned int now);

/* Whether frame `index`, from 0, belongs to the window: 1 or 0, or -116 when its
 * start is not known. */
int FM_BurstWindow_holds(const struct FM_BurstWindow *window, unsigned int index);

/* No frame after the one started at `now` can belong to the window. */
int FM_BurstWindow_isLast(const struct FM_BurstWindow *window, unsigned int now);

/* The time since the window opened, at most its duration. */
unsigned int FM_BurstWindow_elapsed(const struct FM_BurstWindow *window, unsigned int now);

/* Two frames or more fit: one would be no average. */
int FM_BurstWindow_fitsTwo(const struct FM_BurstTiming *timing);

#endif
