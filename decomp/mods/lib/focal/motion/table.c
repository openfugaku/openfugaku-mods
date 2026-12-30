/* The animation table; the contract is in include/focal_animation_table.h
 * and ../MOTION.md. */
#include "focal_animation_table.h"

#include <string.h>

#include "motion_internal.h"

/* The sizes MOTION.md allows a record and a table on the 32-bit ARM targets.
 * A record holds two curves, each with one pointer, so where pointers are
 * wider the limits are wider by that much. */
#define POINTER_GROWTH (2u * (sizeof(void *) - 4u))
typedef char Focal_AnimationRecord_fits[
    sizeof(struct Focal_AnimationRecord) <= 256u + POINTER_GROWTH ? 1 : -1];

/* The step's own marks, beside FOCAL_RECORD_*: cleared before it returns. */
enum {
    MARK_ENDED = 1 << 4,   /* came to rest in this step: its bindings are written */
    MARK_PASSING = 1 << 5, /* a group member that passed its rest test */
};

/* Helpers that several entry points share stay out of line, so that each is
 * linked once. */
#define SHARED __attribute__((noinline))

/* `later - earlier` across the 32-bit millisecond clock's wrap. */
static SHARED double elapsed(double later, double earlier)
{
    double difference = later - earlier;
    if (difference >= 2147483648.0) difference -= 4294967296.0;
    else if (difference <= -2147483648.0) difference += 4294967296.0;
    return difference;
}

/* The slot holding `id`, or -1; an id of 0 finds a free slot. */
static SHARED int find(const struct Focal_AnimationTable *table, uint32_t id)
{
    int slot;
    for (slot = 0; slot < (int)table->capacity; ++slot)
        if (table->records[slot].id == id) return slot;
    return -1;
}

/* The model's record of `id`, or null. */
static SHARED struct Focal_AnimationRecord *record_of(struct Focal_AnimationTable *model,
                                                      uint32_t id)
{
    const int slot = id ? find(model, id) : -1;
    return slot < 0 ? 0 : &model->records[slot];
}

static SHARED uint16_t next_generation(struct Focal_AnimationTable *model)
{
    if (!++model->generation) ++model->generation;
    return model->generation;
}

/* Drop the bindings of `slot`, keeping the order of the rest. */
static SHARED void drop_bindings(struct Focal_AnimationTable *table, unsigned int slot)
{
    unsigned int i, kept = 0;
    for (i = 0; i < table->binding_count; ++i) {
        if (table->bindings[i].slot == slot) continue;
        if (kept != i) table->bindings[kept] = table->bindings[i];
        ++kept;
    }
    table->binding_count = (uint16_t)kept;
}

/* The index of the table's binding of `wanted`'s record, layer and property,
 * or the binding count. */
static SHARED unsigned int find_binding(const struct Focal_AnimationTable *table,
                                        const struct Focal_AnimationBinding *wanted,
                                        unsigned int slot)
{
    unsigned int i;
    for (i = 0; i < table->binding_count; ++i) {
        const struct Focal_AnimationBinding *binding = &table->bindings[i];
        if (binding->slot == slot && binding->layer_id == wanted->layer_id &&
            binding->property == wanted->property) break;
    }
    return i;
}

/* Where a flight starts from `state`. A new target for the motion under way
 * keeps how long it has run and whether it has turned; a TIMED curve always
 * starts over. */
static SHARED void begin_flight(struct Focal_CurveState *state, const struct Focal_Flight *flight)
{
    const int timed = flight->curve.kind == FOCAL_CURVE_TIMED;
    if (flight->flags & FOCAL_FLIGHT_SET_VALUE) state->value = flight->value;
    if (flight->flags & FOCAL_FLIGHT_SET_VELOCITY) state->velocity = flight->velocity;
    if (timed) state->velocity = 0.0f;
    state->from = state->value;
    if (timed || !(flight->flags & FOCAL_FLIGHT_CONTINUE)) {
        state->elapsed_ms = 0.0f;
        state->turned = 0;
    }
    state->stopped = 0;
}

/* The record's flight starts from the state it has. One that takes over a
 * moving record where it is (a retarget) carries on from that record's last
 * step. */
static SHARED void start(struct Focal_AnimationRecord *record)
{
    const struct Focal_Flight *flight = &record->flight;
    const int retarget = record->phase == FOCAL_ANIMATION_MOVING &&
        !(flight->flags & (FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_AT_PRESENTATION));
    begin_flight(&record->state, flight);
    record->on_then = record->held = 0;
    record->phase = FOCAL_ANIMATION_WAITING;
    record->zero_taken = !(flight->flags & FOCAL_FLIGHT_AT_PRESENTATION);
    record->zero_ms = (retarget ? record->last_ms : flight->start_ms) + (double)flight->delay_ms;
}

/* The record is at REST where it is, from `now_ms`. */
static SHARED void halt(struct Focal_AnimationRecord *record, double now_ms)
{
    record->state.velocity = 0.0f;
    record->phase = FOCAL_ANIMATION_REST;
    record->rest_ms = now_ms;
}

/* A live watch whose value has left its range fires, once. */
static SHARED int watch_fires(struct Focal_AnimationRecord *record)
{
    if (record->watch_armed == record->watch_fired) return 0;
    if (!(record->state.value < record->watch_below ||
          record->state.value > record->watch_above)) return 0;
    record->watch_fired = record->watch_armed;
    return 1;
}

/* ---- Storage ---------------------------------------------------------------- */

int Focal_AnimationTable_move(struct Focal_AnimationTable *table,
                              struct Focal_AnimationRecord *records, unsigned int capacity,
                              struct Focal_AnimationBinding *bindings,
                              unsigned int binding_capacity)
{
    if (capacity < table->capacity || capacity > FOCAL_ANIMATION_RECORDS_MAX ||
        binding_capacity < table->binding_count || binding_capacity > 0xffffu) return -1;
    if (table->capacity) memcpy(records, table->records, table->capacity * sizeof *records);
    memset(records + table->capacity, 0, (capacity - table->capacity) * sizeof *records);
    if (table->binding_count)
        memcpy(bindings, table->bindings, table->binding_count * sizeof *bindings);
    table->records = records;
    table->bindings = bindings;
    table->capacity = (uint16_t)capacity;
    table->binding_capacity = (uint16_t)binding_capacity;
    return 0;
}

/* ---- UI side ---------------------------------------------------------------- */

float Focal_AnimationBinding_value(const struct Focal_AnimationBinding *binding, float value)
{
    float result = binding->offset + binding->scale * value;
    if (binding->minimum <= binding->maximum) {
        if (result < binding->minimum) result = binding->minimum;
        if (result > binding->maximum) result = binding->maximum;
    }
    /* From 2^23 up a float is whole already. */
    if ((binding->flags & FOCAL_BINDING_ROUND) && result > -8388608.0f && result < 8388608.0f)
        result = (float)(int32_t)(result + (result < 0.0f ? -0.5f : 0.5f));
    return result;
}

int Focal_AnimationTable_fly(struct Focal_AnimationTable *model, uint32_t id,
                             const struct Focal_Flight *flight)
{
    struct Focal_AnimationRecord *record = record_of(model, id);
    if (!id) return -1;
    if ((flight->flags & FOCAL_FLIGHT_THEN) &&
        (flight->curve.kind == FOCAL_CURVE_TIMED || flight->group)) return -1;
    if (!record) {
        int slot;
        if (!(flight->flags & FOCAL_FLIGHT_SET_VALUE)) return -1;
        slot = find(model, 0);
        if (slot < 0) return FOCAL_ANIMATION_FULL;
        record = &model->records[slot];
        record->id = id;
    }
    record->generation = next_generation(model);
    record->request = FOCAL_REQUEST_FLY;
    record->flight = *flight;
    return (int)(record - model->records);
}

void Focal_AnimationTable_remove(struct Focal_AnimationTable *model, uint32_t id)
{
    struct Focal_AnimationRecord *record = record_of(model, id);
    if (record) record->request = FOCAL_REQUEST_REMOVE;
}

int Focal_AnimationTable_bind(struct Focal_AnimationTable *model, uint32_t id,
                              const struct Focal_AnimationBinding *binding)
{
    const struct Focal_AnimationRecord *record = record_of(model, id);
    unsigned int slot, index;
    if (!record) return -1;
    slot = (unsigned int)(record - model->records);
    index = find_binding(model, binding, slot);
    if (index == model->binding_capacity) return FOCAL_ANIMATION_FULL;
    if (index == model->binding_count) ++model->binding_count;
    model->bindings[index] = *binding;
    model->bindings[index].slot = (uint8_t)slot;
    return (int)index;
}

void Focal_AnimationTable_unbind(struct Focal_AnimationTable *model, uint32_t id)
{
    const struct Focal_AnimationRecord *record = record_of(model, id);
    if (record) drop_bindings(model, (unsigned int)(record - model->records));
}

void Focal_AnimationTable_watch(struct Focal_AnimationTable *model, uint32_t id,
                                float below, float above)
{
    struct Focal_AnimationRecord *record = record_of(model, id);
    if (!record) return;
    record->watch_below = below;
    record->watch_above = above;
    ++record->watch_armed;
}

uint8_t Focal_AnimationTable_group(const struct Focal_AnimationTable *model)
{
    unsigned int group, slot;
    for (group = 1; group < 256u; ++group) {
        for (slot = 0; slot < model->capacity; ++slot)
            if (model->records[slot].id && model->records[slot].flight.group == group) break;
        if (slot == model->capacity) return (uint8_t)group;
    }
    return 0;
}

static SHARED void read_value(const struct Focal_AnimationRecord *record,
                              struct Focal_AnimationValue *out)
{
    out->value = record->state.value;
    out->velocity = record->state.velocity;
    out->elapsed_ms = record->state.elapsed_ms;
    out->rest_ms = record->rest_ms;
    out->seen_ms = record->last_ms;
    out->phase = record->phase;
}

int Focal_AnimationTable_value(const struct Focal_AnimationTable *model, uint32_t id,
                               struct Focal_AnimationValue *out)
{
    const int slot = id ? find(model, id) : -1;
    if (slot < 0) return 0;
    read_value(&model->records[slot], out);
    return 1;
}

/* One record's step to `now_ms`, the time the frame being drawn is
 * presented. */
enum { STEP_IDLE, STEP_HELD, STEP_MOVING, STEP_PASSES, STEP_AT_REST };
static int step_record(struct Focal_AnimationRecord *record, double now_ms);

int Focal_AnimationTable_valueAt(const struct Focal_AnimationTable *model, uint32_t id,
                                 double at_ms, struct Focal_AnimationValue *out)
{
    const int slot = id ? find(model, id) : -1;
    struct Focal_AnimationRecord ahead;
    if (slot < 0) return 0;
    ahead = model->records[slot];
    if (ahead.request == FOCAL_REQUEST_FLY) start(&ahead);
    if (step_record(&ahead, at_ms) == STEP_AT_REST) halt(&ahead, at_ms);
    read_value(&ahead, out);
    return 1;
}

/* ---- Under the claim -------------------------------------------------------- */

int Focal_AnimationTable_commit(struct Focal_AnimationTable *presented,
                                struct Focal_AnimationTable *model,
                                Focal_AnimationReleased released, void *context)
{
    const unsigned int capacity = model->capacity;
    unsigned int slot, i;
    if (presented->capacity != capacity ||
        presented->binding_capacity < model->binding_count) return -1;

    /* 1. Collect. A record marked for removal reports nothing: its slot is
     * free once this commit returns. */
    for (slot = 0; slot < capacity; ++slot) {
        struct Focal_AnimationRecord *wanted = &model->records[slot];
        struct Focal_AnimationRecord *shown = &presented->records[slot];
        const uint8_t marks = shown->marks;
        wanted->marks = shown->marks = 0;
        if (!wanted->id || wanted->id != shown->id ||
            wanted->request == FOCAL_REQUEST_REMOVE) continue;
        wanted->state = shown->state;
        wanted->phase = shown->phase;
        wanted->on_then = shown->on_then;
        wanted->rest_ms = shown->rest_ms;
        wanted->last_ms = shown->last_ms;
        /* A flight the UI side has since replaced or stopped ends unheard. */
        wanted->marks = marks & (wanted->generation == shown->generation ?
            FOCAL_RECORD_FINISHED | FOCAL_RECORD_WATCHED : FOCAL_RECORD_WATCHED);
    }

    /* 2. Apply. What the draw stops writing mid-flight goes back to the
     * layer commit; a record's phase here is still the one before any
     * flight this commit starts. */
    for (i = 0; released && i < presented->binding_count; ++i) {
        const struct Focal_AnimationBinding *binding = &presented->bindings[i];
        if (presented->records[binding->slot].phase == FOCAL_ANIMATION_REST) continue;
        if (model->records[binding->slot].request != FOCAL_REQUEST_REMOVE &&
            find_binding(model, binding, binding->slot) < model->binding_count) continue;
        released(context, binding->layer_id);
    }
    for (slot = 0; slot < capacity; ++slot) {
        struct Focal_AnimationRecord *wanted = &model->records[slot];
        struct Focal_AnimationRecord *shown = &presented->records[slot];
        if (wanted->request == FOCAL_REQUEST_REMOVE) {
            drop_bindings(model, slot);
            memset(wanted, 0, sizeof *wanted);
            memset(shown, 0, sizeof *shown);
            continue;
        }
        if (!wanted->id) continue;
        if (shown->id != wanted->id) {
            /* Only a flight puts a record in the presented table. */
            if (wanted->request != FOCAL_REQUEST_FLY) continue;
            memset(shown, 0, sizeof *shown);
            shown->id = wanted->id;
            /* When a stop before its first commit left it at rest. */
            shown->rest_ms = wanted->rest_ms;
        }
        shown->watch_below = wanted->watch_below;
        shown->watch_above = wanted->watch_above;
        shown->watch_armed = wanted->watch_armed;
        if (wanted->request == FOCAL_REQUEST_FLY) {
            wanted->request = FOCAL_REQUEST_NONE;
            shown->generation = wanted->generation;
            shown->flight = wanted->flight;
            /* From the model's state: what the collect just copied from the
             * presented record, or, for a slot that did not hold this id,
             * zero or where a stop before its first commit left it. */
            shown->state = wanted->state;
            start(shown);
        } else if (shown->phase == FOCAL_ANIMATION_REST && watch_fires(shown)) {
            /* 3. The watch at rest. */
            wanted->marks |= FOCAL_RECORD_WATCHED;
        }
        /* 4. The UI side sees a started flight WAITING at its starting value
         * at once, and has what Focal_AnimationTable_valueAt steps from. */
        wanted->state = shown->state;
        wanted->phase = shown->phase;
        wanted->on_then = shown->on_then;
        wanted->held = shown->held;
        wanted->zero_taken = shown->zero_taken;
        wanted->zero_ms = shown->zero_ms;
    }
    if (model->binding_count)
        memcpy(presented->bindings, model->bindings,
               model->binding_count * sizeof model->bindings[0]);
    presented->binding_count = model->binding_count;
    return 0;
}

int Focal_AnimationTable_stop(struct Focal_AnimationTable *presented,
                              struct Focal_AnimationTable *model, uint32_t id,
                              double now_ms, float *value, float *velocity)
{
    struct Focal_AnimationRecord *wanted = record_of(model, id);
    struct Focal_AnimationRecord *shown;
    unsigned int slot;
    if (!wanted) return 0;
    slot = (unsigned int)(wanted - model->records);
    shown = slot < presented->capacity && presented->records[slot].id == id ?
        &presented->records[slot] : 0;
    if (shown) wanted->state = shown->state;
    /* Its first flight is not committed: where that flight starts. */
    else if (wanted->request == FOCAL_REQUEST_FLY) begin_flight(&wanted->state, &wanted->flight);
    if (value) *value = wanted->state.value;
    if (velocity) *velocity = wanted->state.velocity;
    halt(wanted, now_ms);
    /* A flight asked for goes; a removal mark stays. */
    if (wanted->request == FOCAL_REQUEST_FLY) wanted->request = FOCAL_REQUEST_NONE;
    wanted->generation = next_generation(model);
    if (shown) {
        halt(shown, now_ms);
        shown->generation = wanted->generation;
        shown->marks &= (uint8_t)~FOCAL_RECORD_FINISHED;
    }
    return 1;
}

/* ---- Draw side -------------------------------------------------------------- */

/* One step of a record that rests on its own. Return 1 while it moves. */
static int fly(struct Focal_AnimationRecord *record, float dt_ms)
{
    struct Focal_Flight *flight = &record->flight;
    struct Focal_CurveState *state = &record->state;
    float used;
    if (record->on_then)
        return Focal_Curve_step(&flight->then, state, flight->then_target, dt_ms, 0);
    if (Focal_Curve_step(&flight->curve, state, flight->target, dt_ms, &used)) return 1;
    if (!state->stopped || !(flight->flags & FOCAL_FLIGHT_THEN)) return 0;
    /* A clamp stop continues on `then` for what is left of the step. */
    if (flight->then_velocity_limit != 0.0f) {
        if (state->velocity > flight->then_velocity_limit)
            state->velocity = flight->then_velocity_limit;
        if (state->velocity < -flight->then_velocity_limit)
            state->velocity = -flight->then_velocity_limit;
    }
    if (flight->then.kind == FOCAL_CURVE_TIMED) state->velocity = 0.0f;
    state->from = state->value;
    state->elapsed_ms = 0.0f;
    state->turned = 0;
    state->stopped = 0;
    record->on_then = 1;
    return Focal_Curve_step(&flight->then, state, flight->then_target, dt_ms - used, 0);
}

static int step_record(struct Focal_AnimationRecord *record, double now_ms)
{
    const struct Focal_Flight *flight = &record->flight;
    double since;
    float dt_ms;
    if (record->phase == FOCAL_ANIMATION_REST) return STEP_IDLE;
    if (record->phase == FOCAL_ANIMATION_WAITING) {
        if (!record->zero_taken) {
            record->zero_ms = now_ms + (double)flight->delay_ms;
            if (record->held < flight->hold_frames) {
                /* It stays put for its held frames; time zero is the last
                 * of them. */
                record->zero_taken = ++record->held == flight->hold_frames;
                return STEP_HELD;
            }
            record->zero_taken = 1;
        }
        since = elapsed(now_ms, record->zero_ms);
        if (since < 0.0) return STEP_IDLE;
        record->phase = FOCAL_ANIMATION_MOVING;
    } else {
        since = elapsed(now_ms, record->last_ms);
    }
    record->last_ms = now_ms;
    dt_ms = (float)since;
    if (flight->step_cap_ms > 0.0f && dt_ms > flight->step_cap_ms) dt_ms = flight->step_cap_ms;
    if (flight->group) {
        /* A member that passes its rest test keeps integrating until its
         * group rests. */
        const int outcome = Focal__Curve_run(&flight->curve, &record->state, flight->target,
                                             dt_ms, 0);
        if (outcome == FOCAL__CURVE_PASSES) return STEP_PASSES;
        return outcome == FOCAL__CURVE_AT_REST ? STEP_AT_REST : STEP_MOVING;
    }
    return fly(record, dt_ms) ? STEP_MOVING : STEP_AT_REST;
}

/* The record comes to REST where it is, for the next commit to report. */
static SHARED void rest(struct Focal_AnimationRecord *record, double now_ms)
{
    halt(record, now_ms);
    record->marks |= FOCAL_RECORD_FINISHED | MARK_ENDED;
}

/* The members of `lead`'s group rest together when every one still moving
 * passed its rest test in this step and none waits. No member is passing
 * afterwards. */
static void rest_together(struct Focal_AnimationTable *presented, unsigned int lead,
                          double now_ms)
{
    const uint8_t group = presented->records[lead].flight.group;
    unsigned int slot;
    int together = 1;
#define MEMBER(record) \
    ((record)->phase != FOCAL_ANIMATION_REST && (record)->flight.group == group)
    for (slot = 0; slot < presented->capacity; ++slot) {
        const struct Focal_AnimationRecord *record = &presented->records[slot];
        if (MEMBER(record) && !(record->marks & MARK_PASSING)) together = 0;
    }
    for (slot = lead; slot < presented->capacity; ++slot) {
        struct Focal_AnimationRecord *record = &presented->records[slot];
        if (!MEMBER(record)) continue;
        record->marks &= (uint8_t)~MARK_PASSING;
        if (!together) continue;
        record->state.value = record->flight.target;
        rest(record, now_ms);
    }
#undef MEMBER
}

struct Focal_AnimationStep Focal_AnimationTable_step(struct Focal_AnimationTable *presented,
                                                     double now_ms,
                                                     Focal_AnimationApply apply, void *context)
{
    struct Focal_AnimationStep result;
    unsigned int slot, i;
    int passing = 0;
    result.moving = result.waiting = result.notify = 0;
    result.wake_ms = 0.0;

    for (slot = 0; slot < presented->capacity; ++slot) {
        struct Focal_AnimationRecord *record = &presented->records[slot];
        const int outcome = step_record(record, now_ms);
        if (outcome == STEP_HELD) result.moving = 1;
        if (outcome == STEP_PASSES) {
            record->marks |= MARK_PASSING;
            passing = 1;
        }
        if (outcome == STEP_AT_REST) rest(record, now_ms);
    }
    for (slot = 0; passing && slot < presented->capacity; ++slot)
        if (presented->records[slot].marks & MARK_PASSING)
            rest_together(presented, slot, now_ms);

    for (i = 0; apply && i < presented->binding_count; ++i) {
        const struct Focal_AnimationBinding *binding = &presented->bindings[i];
        const struct Focal_AnimationRecord *record = &presented->records[binding->slot];
        if (record->phase == FOCAL_ANIMATION_REST && !(record->marks & MARK_ENDED)) continue;
        apply(context, binding->layer_id, binding->property,
              Focal_AnimationBinding_value(binding, record->state.value));
    }

    for (slot = 0; slot < presented->capacity; ++slot) {
        struct Focal_AnimationRecord *record = &presented->records[slot];
        record->marks &= (uint8_t)~MARK_ENDED;
        if (watch_fires(record)) record->marks |= FOCAL_RECORD_WATCHED;
        if (record->marks) result.notify = 1;
        if (record->phase == FOCAL_ANIMATION_MOVING) {
            result.moving = 1;
            if (record->flight.flags & FOCAL_FLIGHT_FOLLOWED) result.notify = 1;
        } else if (record->phase == FOCAL_ANIMATION_WAITING &&
                   (!result.waiting || elapsed(record->zero_ms, result.wake_ms) < 0.0)) {
            /* A record that spent a held frame in this step has set
             * `moving` already. */
            result.waiting = 1;
            result.wake_ms = record->zero_ms;
        }
    }
    if (result.moving) {
        result.waiting = 0;
        result.wake_ms = 0.0;
    }
    return result;
}
