#ifndef FM_BURST_AVERAGE_H
#define FM_BURST_AVERAGE_H

/* One press, one burst, one picture: the average of the burst's aligned frames.
 * While a feature wants it, the camera shoots its continuous drive with the
 * electronic shutter, FINE without RAW and one focus for all frames; menus,
 * screens and saved settings keep the photographer's values. X-Processor Pro. */

struct FM_BurstPlan {
    unsigned int window_ms;             /* the long exposure */
    unsigned int exposure_ms;           /* one frame's */
};

struct FM_BurstAverage {
    int (*wanted)(void);                /* the next full press takes a burst; any task */
    /* What to take: asked at the press (UI task), and again when the first frame
     * opens (record task), with focus and exposure fixed. Nonzero refuses. */
    int (*plan)(struct FM_BurstPlan *plan);
    void (*refused)(void);              /* UI task: the press took nothing */
};

/* Once, while the camera starts. */
void FM_BurstAverage_use(const struct FM_BurstAverage *feature);
/* `wanted` changed: hand the settings to the camera again. UI task. */
void FM_BurstAverage_changed(void);
/* Give up a burst on its way; no picture is saved unless it is finished. */
void FM_BurstAverage_cancel(void);
/* The second plan stands: the exposure must not change any more. */
int FM_BurstAverage_isPlanned(void);
/* The burst can average for this plan: two frames or more fit. */
int FM_BurstAverage_canTake(const struct FM_BurstPlan *plan);

#endif
