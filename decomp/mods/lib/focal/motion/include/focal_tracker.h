#ifndef FOCAL_TRACKER_H
#define FOCAL_TRACKER_H

/* The finger tracker (../../MOTION.md, "Finger tracker"): one axis of one
 * touch. It keeps the newest reports, each with its time on the input clock
 * and the frame-clock time it was delivered, and estimates the finger's
 * velocity from them. */

#include <stdint.h>

struct Focal_Tracker {
    float value[8]; uint32_t time[8];  /* input-clock reports, newest last */
    double delivered_ms[8];            /* frame-clock delivery times */
    float velocity, instant;
    uint8_t count, has_instant;
    uint8_t returned;  /* reports Focal_Tracker_presented has returned or passed */
};

/* A touch begins: no reports. */
void Focal_Tracker_begin(struct Focal_Tracker *tracker);
/* A report of `value` at `input_time` on an input clock of
 * `ticks_per_second`, delivered at `delivered_ms` on the frame clock. The
 * velocity is the gesture filter's (the measured UIKit rule): the previous
 * instantaneous velocity weighted by `previous_weight` against the new one.
 * A report no later than the one before it changes no velocity. */
void Focal_Tracker_add(struct Focal_Tracker *tracker, float value, uint32_t input_time,
                       double delivered_ms, float ticks_per_second, float previous_weight);
/* The filtered velocity, per second. */
float Focal_Tracker_velocity(const struct Focal_Tracker *tracker);
/* The value a frame shown at frame time `at_ms` should show: the newest
 * report delivered at least `age_ms` earlier (a drag the transition presents
 * 2 ms behind). Return 1 and write it to *value; it never goes back, so when
 * no newer report qualifies it writes the one it returned last. Return 0,
 * leaving *value alone, before any report has qualified: the owner keeps
 * showing what it shows. The report it returned last is kept while newer
 * ones arrive: a ninth report drops the oldest one not yet returned. */
int Focal_Tracker_presented(struct Focal_Tracker *tracker, double at_ms, float age_ms,
                            float *value);
/* 1 while a report newer than the last one returned has yet to qualify. */
int Focal_Tracker_pending(const struct Focal_Tracker *tracker);
/* When the oldest pending report qualifies for Focal_Tracker_presented with
 * `age_ms`: return 1 and write that frame-clock time to *at_ms. Return 0,
 * leaving *at_ms alone, when nothing is pending. */
int Focal_Tracker_due(const struct Focal_Tracker *tracker, float age_ms, double *at_ms);
/* The two newest reports extrapolated to input-clock time `input_time`, by
 * at most `cap_ticks`; the newest value when there are fewer than two, or
 * when `input_time` is not after the newest or the two share a time. */
float Focal_Tracker_predicted(const struct Focal_Tracker *tracker, uint32_t input_time,
                              uint32_t cap_ticks);
/* d * c * length / (length + c * d): travel past an end. */
float Focal_rubberBand(float distance, float length, float coefficient);

#endif
