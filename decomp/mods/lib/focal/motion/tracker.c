/* The finger tracker; the contract is in include/focal_tracker.h and
 * ../MOTION.md. */
#include "focal_tracker.h"

#define REPORTS 8u

/* The size MOTION.md allows a tracker on the 32-bit ARM targets. */
typedef char Focal_Tracker_fits[sizeof(struct Focal_Tracker) <= 144 ? 1 : -1];

void Focal_Tracker_begin(struct Focal_Tracker *tracker)
{
    tracker->velocity = 0.0f;
    tracker->instant = 0.0f;
    tracker->count = 0;
    tracker->has_instant = 0;
    tracker->returned = 0;
}

void Focal_Tracker_add(struct Focal_Tracker *tracker, float value, uint32_t input_time,
                       double delivered_ms, float ticks_per_second, float previous_weight)
{
    unsigned int i;
    if (tracker->count) {
        const unsigned int newest = tracker->count - 1u;
        const int32_t ticks = (int32_t)(input_time - tracker->time[newest]);
        if (ticks > 0 && ticks_per_second > 0.0f) {
            const float dt = (float)ticks / ticks_per_second;
            const float instant = (value - tracker->value[newest]) / dt;
            /* UIKit weights the previous instantaneous velocity, not the
             * previous filtered result. */
            tracker->velocity = tracker->has_instant ?
                tracker->instant * previous_weight + instant * (1.0f - previous_weight) :
                instant;
            tracker->instant = instant;
            tracker->has_instant = 1;
        }
    }
    if (tracker->count == REPORTS) {
        /* Drop the oldest report. The one presented last stays, so that the
         * presented value never goes back: when it is the oldest, the one
         * after it goes instead. */
        const unsigned int dropped = tracker->returned == 1u ? 1u : 0u;
        for (i = dropped + 1u; i < REPORTS; ++i) {
            tracker->value[i - 1u] = tracker->value[i];
            tracker->time[i - 1u] = tracker->time[i];
            tracker->delivered_ms[i - 1u] = tracker->delivered_ms[i];
        }
        tracker->count = REPORTS - 1u;
        if (tracker->returned > 1u) --tracker->returned;
    }
    tracker->value[tracker->count] = value;
    tracker->time[tracker->count] = input_time;
    tracker->delivered_ms[tracker->count] = delivered_ms;
    ++tracker->count;
}

float Focal_Tracker_velocity(const struct Focal_Tracker *tracker)
{
    return tracker->velocity;
}

int Focal_Tracker_presented(struct Focal_Tracker *tracker, double at_ms, float age_ms,
                            float *value)
{
    unsigned int i;
    for (i = tracker->returned; i < tracker->count; ++i) {
        /* Frame-clock times, across the 32-bit millisecond clock's wrap. */
        double age = at_ms - tracker->delivered_ms[i];
        if (age >= 2147483648.0) age -= 4294967296.0;
        else if (age <= -2147483648.0) age += 4294967296.0;
        if (age >= (double)age_ms) tracker->returned = (uint8_t)(i + 1u);
    }
    if (!tracker->returned) return 0;
    *value = tracker->value[tracker->returned - 1u];
    return 1;
}

int Focal_Tracker_pending(const struct Focal_Tracker *tracker)
{
    return tracker->returned < tracker->count;
}

int Focal_Tracker_due(const struct Focal_Tracker *tracker, float age_ms, double *at_ms)
{
    if (tracker->returned >= tracker->count) return 0;
    *at_ms = tracker->delivered_ms[tracker->returned] + (double)age_ms;
    return 1;
}

float Focal_Tracker_predicted(const struct Focal_Tracker *tracker, uint32_t input_time,
                              uint32_t cap_ticks)
{
    unsigned int newest;
    int32_t ahead, span;
    if (!tracker->count) return 0.0f;
    newest = tracker->count - 1u;
    if (tracker->count < 2u) return tracker->value[newest];
    ahead = (int32_t)(input_time - tracker->time[newest]);
    span = (int32_t)(tracker->time[newest] - tracker->time[newest - 1u]);
    if (ahead <= 0 || span <= 0) return tracker->value[newest];
    if ((uint32_t)ahead > cap_ticks) ahead = (int32_t)cap_ticks;
    return tracker->value[newest] +
        (tracker->value[newest] - tracker->value[newest - 1u]) * (float)ahead / (float)span;
}

float Focal_rubberBand(float distance, float length, float coefficient)
{
    const float reach = length + coefficient * distance;
    if (reach == 0.0f) return 0.0f;
    return distance * coefficient * length / reach;
}
