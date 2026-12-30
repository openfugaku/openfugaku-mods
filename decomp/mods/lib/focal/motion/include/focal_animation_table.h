#ifndef FOCAL_ANIMATION_TABLE_H
#define FOCAL_ANIMATION_TABLE_H

/* The table of running animations (../../MOTION.md, "The animation table"),
 * the only animation type. An animation is a record: its owner asks once for
 * a flight (a curve, a target, optionally a starting value and velocity and
 * a start rule) and for the layer properties its value drives, and from the
 * next commit the draw advances it at every presented frame and writes those
 * properties.
 *
 * There are two tables. The model table belongs to the UI side: owners'
 * requests change it and nothing else reads it. The presented table belongs
 * to the draw: it steps it and nothing else writes it. They meet in the
 * commit, which runs on the UI side while the draw is not stepping. A record
 * has the same slot in both tables: `fly` takes a slot in the model, and
 * only the commit frees it, in both tables at once, by zeroing the record.
 *
 * The table knows no layer tree: the caller passes the function that writes
 * a layer property. Nor does it allocate: a table starts zeroed, with no
 * room, and its caller moves it to more storage when a request finds it full
 * (Focal_AnimationTable_move), so a screen pays only for the records it
 * flies. Absolute times are the toolkit's
 * millisecond count, fractions included; differences of 2^31 ms or more in
 * magnitude are taken across the 32-bit clock's wrap. */

#include <stdint.h>
#include "focal_curve.h"

/* The most records a table holds: a binding names its record in a byte. */
#define FOCAL_ANIMATION_RECORDS_MAX 255u
/* A request that needs more storage than the table has. */
#define FOCAL_ANIMATION_FULL (-2)

/* Properties the draw can write without a layout. */
enum Focal_AnimatedProperty {
    FOCAL_ANIMATE_POSITION_X, FOCAL_ANIMATE_POSITION_Y,
    FOCAL_ANIMATE_BOUNDS_ORIGIN_X, FOCAL_ANIMATE_BOUNDS_ORIGIN_Y,
    FOCAL_ANIMATE_SCALE_X, FOCAL_ANIMATE_SCALE_Y,
    FOCAL_ANIMATE_OPACITY, FOCAL_ANIMATE_DIM,
};

enum { FOCAL_BINDING_ROUND = 1 << 0 }; /* to the nearest whole number, after the clamp */

/* property = clamp(offset + scale * value, minimum, maximum); minimum >
 * maximum is no clamp. */
struct Focal_AnimationBinding {
    uint32_t layer_id;
    float offset, scale, minimum, maximum;
    uint8_t slot;      /* the record's index in the table */
    uint8_t property;  /* enum Focal_AnimatedProperty */
    uint8_t flags;     /* FOCAL_BINDING_* */
};
float Focal_AnimationBinding_value(const struct Focal_AnimationBinding *binding, float value);

enum {
    FOCAL_FLIGHT_SET_VALUE = 1 << 0,       /* start from `value`, not from where it is */
    FOCAL_FLIGHT_SET_VELOCITY = 1 << 1,    /* start with `velocity`, not the one it has */
    FOCAL_FLIGHT_AT_PRESENTATION = 1 << 2, /* time zero is the first frame drawn after the commit */
    FOCAL_FLIGHT_THEN = 1 << 3,            /* a clamp stop continues on `then` */
    FOCAL_FLIGHT_FOLLOWED = 1 << 4,        /* its owner also runs on the UI side while it moves */
    FOCAL_FLIGHT_CONTINUE = 1 << 5,        /* a new target for the motion under way: keep `elapsed_ms` and `turned` */
};

/* What an owner asks for. */
struct Focal_Flight {
    struct Focal_Curve curve;
    float target;
    float value, velocity;   /* with the SET flags */
    double start_ms;         /* time zero, without AT_PRESENTATION (a retarget: its last step) */
    float delay_ms;          /* added to time zero; negative starts that far into the flight */
    float step_cap_ms;       /* the longest step; 0 none */
    uint8_t hold_frames;     /* AT_PRESENTATION: drawn frames it stays put; time zero is the last of them */
    uint8_t flags;           /* FOCAL_FLIGHT_* */
    uint8_t group;           /* nonzero: rests together with the records sharing it */
    struct Focal_Curve then; /* THEN: the curve after a clamp stop */
    float then_target;
    float then_velocity_limit; /* THEN: the stop's velocity is limited to this magnitude; 0 none */
};

enum Focal_AnimationPhase {
    FOCAL_ANIMATION_REST,    /* at its value; the table writes nothing for it */
    FOCAL_ANIMATION_WAITING, /* before its time zero plus delay */
    FOCAL_ANIMATION_MOVING,
};
enum { FOCAL_REQUEST_NONE, FOCAL_REQUEST_FLY, FOCAL_REQUEST_REMOVE };
/* A record's marks. Presented: since the last commit, which collects them.
 * Model: what the last commit reported for it. */
enum {
    FOCAL_RECORD_FINISHED = 1 << 0, /* its flight ended */
    FOCAL_RECORD_WATCHED = 1 << 1,  /* its value left its watched range */
};

/* What the draw advances (from `on_then` on), the model holds as the last
 * commit saw it. */
struct Focal_AnimationRecord {
    uint32_t id;          /* the owner's handle; 0 is a free slot */
    uint16_t generation;  /* of the request that made it what it is */
    uint8_t request;      /* model: FOCAL_REQUEST_* since the last commit */
    uint8_t phase;        /* enum Focal_AnimationPhase */
    uint8_t on_then;      /* it continued onto `then` */
    uint8_t held;         /* frames held so far */
    uint8_t zero_taken;   /* time zero is known */
    uint8_t watch_armed, watch_fired; /* the watch is live while they differ */
    uint8_t marks;        /* FOCAL_RECORD_*; the step also keeps its own here */
    struct Focal_Flight flight;
    struct Focal_CurveState state; /* presented: where it is. model: where the last commit saw it */
    double zero_ms, last_ms;       /* time zero plus delay, and the last step */
    double rest_ms;                /* when it last came to REST */
    float watch_below, watch_above;
};

struct Focal_AnimationTable {
    struct Focal_AnimationRecord *records;   /* `capacity` of them */
    struct Focal_AnimationBinding *bindings; /* `binding_capacity` */
    uint16_t capacity, binding_capacity;
    uint16_t binding_count;
    uint16_t generation;  /* model: the last one handed out */
};

/* Move what the table holds to the storage given, which must not overlap the
 * old, each record keeping its slot; the rest of the new records are zeroed
 * and the old storage is no longer read. -1 and nothing changes when the new
 * storage is smaller than the table's capacity or the bindings it holds. */
int Focal_AnimationTable_move(struct Focal_AnimationTable *table,
                              struct Focal_AnimationRecord *records, unsigned int capacity,
                              struct Focal_AnimationBinding *bindings,
                              unsigned int binding_capacity);

/* ---- UI side, on the model table ------------------------------------------
 * A request never reads the presented table. Lookups by id search the model
 * table; an id of 0 names no record. */

/* Fly `id` as `flight` says, from the next commit. Uses `id`'s slot, or a
 * free one for an id the table does not hold, and hands the record a new
 * generation (a 16-bit counter that skips 0), replacing a request not yet
 * committed. Returns the slot. Returns FOCAL_ANIMATION_FULL and changes
 * nothing when the id is new and no slot is free (its caller moves the table
 * to more records and asks again), and -1 when `id` is 0, when the id is new
 * and the flight has no SET_VALUE, or when the flight has THEN on a TIMED curve or
 * in a group. */
int Focal_AnimationTable_fly(struct Focal_AnimationTable *model, uint32_t id,
                             const struct Focal_Flight *flight);
/* Give up `id`'s slot and bindings at the next commit; the record keeps its
 * id until then. A `fly` for the same id before that commit keeps the slot
 * and the bindings. */
void Focal_AnimationTable_remove(struct Focal_AnimationTable *model, uint32_t id);
/* Drive a property from `id`'s value: replaces `id`'s binding of the same
 * layer and property, or adds one; the binding's `slot` is set to `id`'s.
 * Returns the binding's index, -1 when `id` has no record, or
 * FOCAL_ANIMATION_FULL when a new binding finds the bindings full. It changes no generation and restarts nothing; neither do
 * `unbind` and `watch`. */
int Focal_AnimationTable_bind(struct Focal_AnimationTable *model, uint32_t id,
                              const struct Focal_AnimationBinding *binding);
/* Drop every binding of `id`. */
void Focal_AnimationTable_unbind(struct Focal_AnimationTable *model, uint32_t id);
/* Report once when `id`'s value is outside below..above; arms the watch. It
 * fires again only after another call. */
void Focal_AnimationTable_watch(struct Focal_AnimationTable *model, uint32_t id,
                                float below, float above);
/* The lowest group number no record of the model flies with; 0 when none is
 * free. It is taken once a record flies with it. */
uint8_t Focal_AnimationTable_group(const struct Focal_AnimationTable *model);

struct Focal_AnimationValue {
    float value, velocity;
    float elapsed_ms;  /* of its flight */
    double rest_ms;    /* when it last came to rest, on the draw's clock */
    double seen_ms;    /* the draw's step it was read at */
    uint8_t phase;     /* enum Focal_AnimationPhase */
};
/* `id` as the last commit saw it; 0 without a record. */
int Focal_AnimationTable_value(const struct Focal_AnimationTable *model, uint32_t id,
                               struct Focal_AnimationValue *out);
/* `id` as the draw will show it in the frame presented at `at_ms`, if
 * nothing about it changes before then: a copy of the model's record is
 * stepped by the draw's own rules, alone (a group's members do not wait for
 * each other here). A flight not committed yet starts as the commit will
 * start it. The record is not changed. A follower reads this with the time
 * of the frame it prepares, so what it places is not a frame behind. */
int Focal_AnimationTable_valueAt(const struct Focal_AnimationTable *model, uint32_t id,
                                 double at_ms, struct Focal_AnimationValue *out);

/* ---- Under the claim, both tables ------------------------------------------ */

/* Called for a layer whose property the table stops writing while its
 * record is not at rest (a binding or record removed mid-flight): the
 * toolkit marks the layer for the layer commit, so the presentation takes
 * the model's value again. */
typedef void (*Focal_AnimationReleased)(void *context, uint32_t layer_id);

/* Both tables have the same capacity, and the presented one room for the
 * model's bindings; the commit returns -1 and does nothing when they do not,
 * and 0 otherwise.
 * 1. Collect: for every slot holding the same id in both tables, copy the
 *    presented state, phase and times into the model record. Its marks
 *    become the presented WATCHED mark and, when the generations also match,
 *    the FINISHED one (otherwise it belongs to a flight the UI side has
 *    since replaced or stopped, and is dropped), leaving out slots marked
 *    for removal; the presented marks are cleared.
 * 2. Apply, slot by slot: a model record marked for removal is zeroed in
 *    both tables; every other model record's watch range and arm count are
 *    copied; the bindings are copied whole (`released` is called for each
 *    binding that existed in the presented table and no longer does, when
 *    its record was not at rest, and for the bindings of a removed record
 *    likewise); and each model record with FOCAL_REQUEST_FLY starts its
 *    flight in the presented record and loses the request.
 * 3. Watch at rest: every presented record at REST with a live watch is
 *    tested as the step tests it, and its model record marked WATCHED.
 * 4. The model record of each flight started in step 2 takes the presented
 *    record's state and phase, so the UI side sees it WAITING at its
 *    starting value at once.
 *
 * Starting a flight: the presented record takes the model record's id,
 * generation and flight; a presented slot that did not hold this id starts
 * from a zeroed record with the model record's state (where a `stop` before
 * its first commit left it). The state keeps its value and velocity, with
 * `stopped`, `on_then` and `held` cleared, and `elapsed_ms` 0 and `turned`
 * cleared unless the flight has CONTINUE on a curve that is not TIMED;
 * SET_VALUE replaces the value, SET_VELOCITY the velocity; a TIMED curve
 * takes velocity 0 and `from` the starting value. The phase is WAITING. With
 * AT_PRESENTATION `zero_taken` is 0; without it `zero_ms` is
 * `start_ms + delay_ms` and `zero_taken` is 1, except that a flight without
 * SET_VALUE on a MOVING record (a retarget) takes the record's last step for
 * `start_ms`: it carries on from where its state was stepped.
 *
 * `released` may be null. */
int Focal_AnimationTable_commit(struct Focal_AnimationTable *presented,
                                struct Focal_AnimationTable *model,
                                Focal_AnimationReleased released, void *context);
/* Stop `id` where the draw has it, now, in both tables: at REST on its
 * current value with velocity 0 and `rest_ms` `now_ms`, a flight requested
 * for it dropped (a removal mark stays), a new generation and its FINISHED
 * mark cleared, so nothing about the stopped flight is reported later (a
 * watch report is: it follows the id). Writes the value and the velocity it
 * had; either pointer may be null. When the presented table does not hold
 * `id` yet (its first flight is not committed), the model record comes to
 * rest on that flight's starting value and keeps it for the flight that
 * follows. 0 when the model has no record. The owner sets its model
 * properties from the value (a finger catches a moving list at exactly what
 * is shown). */
int Focal_AnimationTable_stop(struct Focal_AnimationTable *presented,
                              struct Focal_AnimationTable *model, uint32_t id,
                              double now_ms, float *value, float *velocity);

/* ---- Draw side, on the presented table -------------------------------------- */

typedef void (*Focal_AnimationApply)(void *context, uint32_t layer_id,
                                     uint8_t property, float value);
struct Focal_AnimationStep {
    uint8_t moving;   /* something moved or is held: draw again at the next refresh */
    uint8_t waiting;  /* nothing moves, but a flight starts at wake_ms: draw then */
    uint8_t notify;   /* run a UI step: something ended, left its watch, or is followed */
    double wake_ms;
};
/* Step every record to `now_ms`, the time the frame being drawn is
 * presented, and write the bindings of every record that is not at rest and
 * of every record that came to rest in this step.
 *
 * Time zero at presentation: a WAITING record without `zero_taken` and with
 * `held < hold_frames` increments `held`, sets `zero_ms` to
 * `now_ms + delay_ms`, sets `zero_taken` when `held` reaches `hold_frames`,
 * and does nothing else in that step: it stays put for its held frames, and
 * its time zero is the last of them, so the frame after steps a whole frame
 * interval. A record with no held frames sets `zero_ms` to
 * `now_ms + delay_ms` and `zero_taken` at its first step, and the same step
 * goes on: with no delay the first drawn frame shows the starting value,
 * and with a delay of -17 it shows 17 ms of the flight.
 *
 * Moving: a WAITING record with `zero_taken` becomes MOVING at the first
 * step with `now_ms >= zero_ms`, and steps `now_ms - zero_ms` in that step.
 * A MOVING record steps `now_ms - last_ms`. Either step is limited to
 * `step_cap_ms` when that is nonzero, and `last_ms` becomes `now_ms`
 * regardless.
 *
 * One step is Focal_Curve_step on the record's curve and state toward its
 * target. When it returns at rest after a clamp stop, the flight has THEN
 * and has not continued yet, the record continues: the stop's velocity is
 * limited to `then_velocity_limit` (and is 0, with `from` the stop's value,
 * when `then` is TIMED), the curve and target become `then` and
 * `then_target`, and the same step runs the unused time on the new curve.
 * Otherwise the record is at REST on the value the curve left it, with
 * velocity 0, `rest_ms` this step's `now_ms`, and marked FINISHED.
 *
 * Groups: MOVING records with the same nonzero `group` step without the snap
 * of a spring that passes its rest test. A member whose step puts it at rest
 * (its end time, no overshoot, a clamp stop) comes to REST alone. Members
 * that pass their rest test stay MOVING where the step put them; when every
 * member still MOVING passes in the same step, each takes its target,
 * velocity 0, REST and FINISHED. A member WAITING keeps the others from
 * resting together.
 *
 * The watch: after the step a record with a live watch whose value is below
 * `watch_below` or above `watch_above` is marked WATCHED and is no
 * longer live.
 *
 * It returns `moving` when a record is MOVING, or spent a held frame in
 * this step (its last one included); otherwise `waiting` when a record is
 * WAITING for its time zero, with `wake_ms` the earliest such `zero_ms`;
 * and `notify` when a record is marked or a MOVING record has FOLLOWED. `apply` may be null. */
struct Focal_AnimationStep Focal_AnimationTable_step(struct Focal_AnimationTable *presented,
                                                     double now_ms,
                                                     Focal_AnimationApply apply, void *context);

#endif
