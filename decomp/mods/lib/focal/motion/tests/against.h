#ifndef FOCAL_MOTION_AGAINST_H
#define FOCAL_MOTION_AGAINST_H

/* Shared by the checks against today's integrators (../../MOTION.md,
 * "Checks"): each replays the frames the old public advance function is
 * given, steps a table holding the mechanism's record at the same clock
 * times, and measures the largest position difference and the difference in
 * rest time. Each prints what it measured, so the numbers are in the check's
 * output. */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "focal_animation_table.h"

#define AGAINST_RECORDS 8u

/* A model table and a presented table: the check plays the UI side (a
 * request, then the commit) and the draw (one step per frame). */
struct against_tables {
    struct Focal_AnimationTable model, presented;
    uint32_t finished; /* the slots the last commit reported finished */
    struct Focal_AnimationRecord records[2][AGAINST_RECORDS];
    struct Focal_AnimationBinding bindings[2][1];
};

static inline void against_tables_begin(struct against_tables *tables)
{
    memset(tables, 0, sizeof *tables);
    (void)Focal_AnimationTable_move(&tables->model, tables->records[0], AGAINST_RECORDS,
                                    tables->bindings[0], 1);
    (void)Focal_AnimationTable_move(&tables->presented, tables->records[1], AGAINST_RECORDS,
                                    tables->bindings[1], 1);
}

/* A flight on `curve` toward `target` whose time zero is `start_ms`, from
 * where the record is. */
static inline struct Focal_Flight against_flight(const struct Focal_Curve *curve, float target,
                                                 double start_ms)
{
    struct Focal_Flight flight;
    memset(&flight, 0, sizeof flight);
    flight.curve = *curve;
    flight.target = target;
    flight.start_ms = start_ms;
    return flight;
}

/* The same flight from `value` with `velocity`: a record's first. */
static inline struct Focal_Flight against_flight_from(const struct Focal_Curve *curve,
                                                      float target, double start_ms,
                                                      float value, float velocity)
{
    struct Focal_Flight flight = against_flight(curve, target, start_ms);
    flight.flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_SET_VELOCITY;
    flight.value = value;
    flight.velocity = velocity;
    return flight;
}

static inline void against_commit(struct against_tables *tables)
{
    unsigned int slot;
    (void)Focal_AnimationTable_commit(&tables->presented, &tables->model, 0, 0);
    tables->finished = 0;
    for (slot = 0; slot < AGAINST_RECORDS; ++slot)
        if (tables->model.records[slot].marks & FOCAL_RECORD_FINISHED)
            tables->finished |= 1u << slot;
}

/* The UI side: request the flight and commit it. Returns the record's slot. */
static inline int against_fly(struct against_tables *tables, uint32_t id,
                              const struct Focal_Flight *flight)
{
    const int slot = Focal_AnimationTable_fly(&tables->model, id, flight);
    against_commit(tables);
    return slot;
}

/* The draw: step to the frame's time. 1 while a record is not at rest. */
static inline int against_step(struct against_tables *tables, double now_ms)
{
    const struct Focal_AnimationStep step =
        Focal_AnimationTable_step(&tables->presented, now_ms, 0, 0);
    return step.moving || step.waiting;
}

/* What the draw shows for the record in `slot`. */
static inline float against_shown(const struct against_tables *tables, int slot)
{
    return tables->presented.records[slot].state.value;
}

struct against {
    const char *name;
    double largest;    /* position difference, in the mechanism's units */
    double largest_at; /* ms since the motion began */
    double old_rest_ms, new_rest_ms; /* when each stopped moving; negative while moving */
};

static struct against against_begin(const char *name)
{
    struct against result;
    result.name = name;
    result.largest = 0.0;
    result.largest_at = 0.0;
    result.old_rest_ms = result.new_rest_ms = -1.0;
    return result;
}

/* One frame: both positions after it, and whether each still moves. */
static void against_frame(struct against *result, double elapsed_ms, double old_value,
                          double new_value, int old_moving, int new_moving)
{
    const double difference = fabs(old_value - new_value);
    if (difference > result->largest) {
        result->largest = difference;
        result->largest_at = elapsed_ms;
    }
    if (!old_moving && result->old_rest_ms < 0.0) result->old_rest_ms = elapsed_ms;
    if (!new_moving && result->new_rest_ms < 0.0) result->new_rest_ms = elapsed_ms;
}

static int against_done(const struct against *result)
{
    return result->old_rest_ms >= 0.0 && result->new_rest_ms >= 0.0;
}

static double against_rest_difference(const struct against *result)
{
    return result->new_rest_ms - result->old_rest_ms;
}

static void against_report(const struct against *result, const char *unit)
{
    printf("  %-44s largest difference %8.4f %s at %6.1f ms; rest %7.1f ms old, %7.1f ms new (%+.1f ms)\n",
           result->name, result->largest, unit, result->largest_at, result->old_rest_ms,
           result->new_rest_ms, against_rest_difference(result));
}

#endif
