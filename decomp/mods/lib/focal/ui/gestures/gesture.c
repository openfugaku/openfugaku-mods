/* Touch objects and gesture recognizers; the contract is in
 * ../include/focal_gesture.h. */
#include "focal_ui.h"
#include "../ui_internal.h"

#include <string.h>

enum candidate_state { POSSIBLE, ACTIVE, DONE, FAILED, CANCELED };

static float magnitude(float value) { return value < 0.0f ? -value : value; }

/* Signed input-clock difference in milliseconds. */
static int is_pan(uint8_t kind)
{
    return kind == FOCAL_GESTURE_PAN || kind == FOCAL_GESTURE_EDGE_PAN;
}

static float elapsed_ms(const struct Focal_Gestures *g, uint32_t later, uint32_t earlier)
{
    return (float)(int32_t)(later - earlier) / g->params->clock_per_ms;
}

static int due(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) >= 0; }

/* ---- Attachments ------------------------------------------------------- */

static void free_slot(struct Focal_GestureAttachment *a)
{
    uint16_t generation = (uint16_t)(a->generation + 1u);
    memset(a, 0, sizeof *a);
    a->generation = generation;
}

/* Doubles the attachment table, keeping every slot's index and generation. */
static int grow(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    const unsigned int capacity = g->attachment_capacity ?
        2u * g->attachment_capacity : FOCAL_GESTURE_FIRST_ATTACHMENTS;
    struct Focal_GestureAttachment *table;
    if (capacity >= FOCAL_GESTURE_NONE || !ui->allocate || g->retired) return -1;
    table = ui->allocate(capacity * (unsigned int)sizeof *table);
    if (!table) return -1;
    memset(table, 0, capacity * sizeof *table);
    if (g->attachment_capacity)
        memcpy(table, g->attachments, g->attachment_capacity * sizeof *table);
    if (g->running) g->retired = g->attachments;
    else if (g->attachments && ui->release) ui->release(g->attachments);
    g->attachments = table;
    g->attachment_capacity = (uint16_t)capacity;
    return 0;
}

static void release_retired(struct Focal_UI *ui)
{
    if (ui->gestures.retired && ui->release) ui->release(ui->gestures.retired);
    ui->gestures.retired = 0;
}

/* The table is storage for attachments, not for the UI: once none is left
 * and no gesture, hover or delivery refers to a slot, it goes back to the
 * allocator. A UI kept mounted without recognizers (a shooting layer after
 * a picker closes) then holds no gesture storage, as one never touched. */
static void release_empty(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    unsigned int slot;
    if (!g->attachments || g->running || g->retired || g->active || g->candidate_count ||
        g->hovered_slot != FOCAL_GESTURE_NONE || !ui->release)
        return;
    for (slot = 0; slot < g->attachment_capacity; ++slot)
        if (g->attachments[slot].id) return;
    ui->release(g->attachments);
    g->attachments = 0;
    g->attachment_capacity = 0;
}

/* An element has one recognizer of each kind. */
uint16_t Focal_Gesture_attach(uint32_t id, uint8_t kind,
                               uint8_t flags, Focal_GestureAction action,
                               void *context)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return FOCAL_GESTURE_NONE; }
    struct Focal_Gestures *g = &ui->gestures;
    const uint16_t layer = ui->layout.running;
    uint16_t slot, found = FOCAL_GESTURE_NONE, free = FOCAL_GESTURE_NONE;
    struct Focal_GestureAttachment *a;
    if (layer == FOCAL_LAYER_NONE || !id || !action || kind > FOCAL_GESTURE_PRESS) {
        ui->error = 1;
        ui->error_name = "Focal_Gesture_attach";
        return FOCAL_GESTURE_NONE;
    }
    for (slot = 0; slot < g->attachment_capacity; ++slot) {
        a = &g->attachments[slot];
        if (a->id == id && a->kind == kind) { found = slot; break; }
        if (!a->id && free == FOCAL_GESTURE_NONE) free = slot;
    }
    if (found == FOCAL_GESTURE_NONE) {
        if (free == FOCAL_GESTURE_NONE) {
            free = g->attachment_capacity;
            if (grow(ui)) {
                ui->error = 1;
                ui->error_name = "Focal_Gesture_attach.memory";
                return FOCAL_GESTURE_NONE;
            }
        }
        found = free;
        a = &g->attachments[found];
        a->id = id;
        a->kind = kind;
        uint16_t live = 0;
        for (uint32_t i = 0; i < g->attachment_capacity; ++i) live += g->attachments[i].id != 0;
        if (live > g->attachment_peak) g->attachment_peak = live;
    }
    a = &g->attachments[found];
    a->layer = layer;
    a->layer_id = ui->tree->layers[layer].model.id;
    a->seen_pass = ui->layout.passes;
    a->flags = flags;
    a->action = action;
    a->context = context;
    /* Relations and parameters are declared again by the pass that attaches. */
    a->require = a->together = FOCAL_GESTURE_NONE;
    a->duration_ms = 0.0f;
    a->touch_slop = a->pointer_slop = 0;
    return found;
}

static int valid_handle(const struct Focal_UI *ui, uint16_t handle)
{
    return handle < ui->gestures.attachment_capacity && ui->gestures.attachments[handle].id;
}

void Focal_Gesture_requireFailure(uint16_t waiting,
                                    uint16_t required)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    if (valid_handle(ui, waiting) && valid_handle(ui, required) && waiting != required)
        ui->gestures.attachments[waiting].require = required;
}

void Focal_Gesture_simultaneous(uint16_t a, uint16_t b)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    if (!valid_handle(ui, a) || !valid_handle(ui, b) || a == b) return;
    ui->gestures.attachments[a].together = b;
    ui->gestures.attachments[b].together = a;
}

void Focal_Gesture_minimumDuration(uint16_t long_press, float ms)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    if (valid_handle(ui, long_press) &&
        ui->gestures.attachments[long_press].kind == FOCAL_GESTURE_LONG_PRESS)
        ui->gestures.attachments[long_press].duration_ms = ms;
}

void Focal_Gesture_panSlop(uint16_t pan, float touch, float pointer)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    if (!valid_handle(ui, pan) || ui->gestures.attachments[pan].kind != FOCAL_GESTURE_PAN) return;
    ui->gestures.attachments[pan].touch_slop = touch;
    ui->gestures.attachments[pan].pointer_slop = pointer;
}

void Focal_Gesture_passEnd(struct Focal_UI *ui, uint16_t index, uint32_t pass)
{
    unsigned int slot;
    for (slot = 0; slot < ui->gestures.attachment_capacity; ++slot) {
        struct Focal_GestureAttachment *a = &ui->gestures.attachments[slot];
        if (a->id && a->layer == index && a->seen_pass != pass) free_slot(a);
    }
    release_empty(ui);
}

void Focal_Gesture_reclaim(struct Focal_UI *ui)
{
    unsigned int slot;
    for (slot = 0; slot < ui->gestures.attachment_capacity; ++slot) {
        struct Focal_GestureAttachment *a = &ui->gestures.attachments[slot];
        if (a->id && !Focal_Layer_holds(ui->tree, a->layer, a->layer_id)) free_slot(a);
    }
    release_empty(ui);
}

void Focal_Gesture_reset(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    release_retired(ui);
    if (g->attachments && ui->release) ui->release(g->attachments);
    g->attachments = 0;
    g->attachment_capacity = 0;
    memset(g->fingers, 0, sizeof g->fingers);
    g->candidate_count = 0;
    g->active = g->fingers_down = g->cancel_requested = 0;
    g->hovered_slot = FOCAL_GESTURE_NONE;
    g->hovered_generation = 0;
}

uint32_t Focal_GestureAttachment_peak(const struct Focal_UI *ui)
{
    return ui ? ui->gestures.attachment_peak : 0;
}

/* ---- Calls -------------------------------------------------------------- */

static struct Focal_GestureAttachment *attachment_of(struct Focal_UI *ui,
    const struct Focal_GestureCandidate *c)
{
    if (c->slot >= ui->gestures.attachment_capacity) return 0;
    struct Focal_GestureAttachment *a = &ui->gestures.attachments[c->slot];
    return a->id && a->generation == c->generation ? a : 0;
}

static const struct Focal_Touch *primary(const struct Focal_Gestures *g)
{
    return &g->fingers[g->primary];
}

static float pinch_distance_squared(const struct Focal_Gestures *g)
{
    float dx = g->fingers[0].x - g->fingers[1].x;
    float dy = g->fingers[0].y - g->fingers[1].y;
    return dx * dx + dy * dy;
}

static float root_of(float number)
{
#if defined(__arm__) && defined(__ARM_FP) && (__ARM_FP & 4)
    float root;
    __asm__("vsqrt.f32 %0, %1" : "=t"(root) : "t"(number));
    return root;
#elif defined(__arm__)
    /* Soft-float ARM targets link no sqrtf: scale into [1, 4) by powers of
     * four (exact) and take Newton iterations there. */
    float scaled = number, guess;
    int scale = 0, i;
    if (number <= 0.0f) return 0.0f;
    while (scaled >= 4.0f) { scaled *= 0.25f; ++scale; }
    while (scaled < 1.0f) { scaled *= 4.0f; --scale; }
    guess = 0.5f * (scaled + 1.0f);
    for (i = 0; i < 6; ++i) guess = 0.5f * (guess + scaled / guess);
    while (scale > 0) { guess *= 2.0f; --scale; }
    while (scale < 0) { guess *= 0.5f; ++scale; }
    return guess;
#else
    return __builtin_sqrtf(number);
#endif
}

/* The touched point in the attached element's layer: the element's own
 * layer, or the layer whose pass declared it. */
static void local_point(const struct Focal_UI *ui, const struct Focal_GestureAttachment *a,
                        float x, float y, float *local_x, float *local_y)
{
    uint16_t layer = Focal_Layer_find(ui->tree, a->id);
    struct Focal_LayerMap map;
    if (layer == FOCAL_LAYER_NONE) layer = a->layer;
    if (layer >= ui->tree->count) { *local_x = x; *local_y = y; return; }
    Focal_Layer_contentMap(ui->tree, layer, &map);
    *local_x = map.scale_x != 0.0f ? (x - map.x) / map.scale_x : x;
    *local_y = map.scale_y != 0.0f ? (y - map.y) / map.scale_y : y;
}

static float clamp_velocity(const struct Focal_Gestures *g, float v)
{
    float limit = g->params->velocity_limit;
    return v > limit ? limit : v < -limit ? -limit : v;
}

/* Run the candidate's action; 0 when it is gone. */
static int call(struct Focal_UI *ui, struct Focal_GestureCandidate *c, uint8_t phase)
{
    struct Focal_Gestures *g = &ui->gestures;
    struct Focal_GestureAttachment *a = attachment_of(ui, c);
    const struct Focal_Touch *t = primary(g);
    struct Focal_Gesture view;
    int consumes = phase != FOCAL_GESTURE_SHOULD_RECEIVE &&
        phase != FOCAL_GESTURE_SHOULD_BEGIN;
    int result;
    if (!a || !a->action) return 0;
    memset(&view, 0, sizeof view);
    view.kind = a->kind;
    view.phase = phase;
    view.handle = c->slot;
    view.attached = a->id;
    view.element = g->hit_element;
    view.layer = g->hit_layer;
    view.x = t->x;
    view.y = t->y;
    if (a->kind == FOCAL_GESTURE_PINCH && g->pinch_start_squared > 0.0f) {
        view.x = (g->fingers[0].x + g->fingers[1].x) * 0.5f;
        view.y = (g->fingers[0].y + g->fingers[1].y) * 0.5f;
        view.scale = phase == FOCAL_GESTURE_BEGAN ? 1.0f :
            root_of(pinch_distance_squared(g) / g->pinch_start_squared);
    }
    local_point(ui, a, view.x, view.y, &view.local_x, &view.local_y);
    view.start_x = t->down_x;
    view.start_y = t->down_y;
    view.down_time = t->down_time;
    view.translation_x = t->x - c->origin_x;
    view.translation_y = t->y - c->origin_y;
    view.presented_x = view.translation_x;
    view.presented_y = view.translation_y;
    if (is_pan(a->kind) && phase == FOCAL_GESTURE_CHANGED) {
        view.presented_x = t->predicted_x - c->origin_x;
        view.presented_y = t->predicted_y - c->origin_y;
    }
    view.velocity_x = Focal_Tracker_velocity(&t->track_x);
    view.velocity_y = Focal_Tracker_velocity(&t->track_y);
    if (phase == FOCAL_GESTURE_ENDED) {
        if (elapsed_ms(g, t->time, t->moved_time) > g->params->release_still_ms)
            view.velocity_x = view.velocity_y = 0.0f;
        view.velocity_x = clamp_velocity(g, view.velocity_x);
        view.velocity_y = clamp_velocity(g, view.velocity_y);
        if (is_pan(a->kind)) {
            int horizontal = c->axis == 1;
            float delta = horizontal ? t->x - t->down_x : t->y - t->down_y;
            float sign = c->sign < 0 ? -1.0f : 1.0f;
            float distance = delta * sign;
            float speed = (horizontal ? view.velocity_x : view.velocity_y) * sign;
            uint16_t layer = Focal_Layer_find(ui->tree, a->id);
            float extent = 0.0f;
            if (layer == FOCAL_LAYER_NONE) layer = a->layer;
            if (layer < ui->tree->count)
                extent = horizontal ? ui->tree->layers[layer].model.width : ui->tree->layers[layer].model.height;
            /* Paging: a slow drag past the fraction, or a flick that way. */
            if ((extent > 0.0f && distance >= g->params->swipe_fraction * extent) ||
                (distance > 0.0f && speed >= g->params->swipe_velocity))
                view.swipe = (uint8_t)(1 + (horizontal ? (sign < 0 ? FOCAL_LEFT : FOCAL_RIGHT)
                                                       : (sign < 0 ? FOCAL_UP : FOCAL_DOWN)));
        }
    }
    view.time = t->time;
    view.moved_time = t->moved_time;
    view.time_ms = g->call_ms;
    if (consumes && a->kind != FOCAL_GESTURE_PINCH) {
        view.samples = &t->samples[c->delivered];
        view.sample_count = (uint8_t)(t->sample_count - c->delivered);
        c->delivered = t->sample_count;
    }
    /* A tap can be delivered between layout frames. A spring started by a
     * focus delegate must see the same event time as the recognizer. */
    const double frame_ms = ui->now_ms;
    if (view.time_ms) ui->now_ms = view.time_ms;
    result = a->action(a->context, &view);
    ui->now_ms = frame_ms;
    if (g->observe) g->observe(g->observe_context, &view, result);
    return result;
}

/* ---- Transitions -------------------------------------------------------- */

static void cancel_content(struct Focal_UI *ui, uint8_t depth);

static void fail(struct Focal_UI *ui, struct Focal_GestureCandidate *c)
{
    if (c->state != POSSIBLE) return;
    c->state = FAILED;
    if (c->pressed) {
        c->pressed = 0;
        (void)call(ui, c, FOCAL_GESTURE_UNPRESSED);
    }
}

static void cancel(struct Focal_UI *ui, struct Focal_GestureCandidate *c)
{
    if (c->state == POSSIBLE) fail(ui, c);
    else if (c->state == ACTIVE) {
        c->state = CANCELED;
        (void)call(ui, c, FOCAL_GESTURE_CANCELED);
    }
}

static void cancel_all(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    unsigned int i;
    for (i = 0; i < g->candidate_count; ++i) cancel(ui, &g->candidates[i]);
}

static int continuous(uint8_t kind) { return kind != FOCAL_GESTURE_TAP; }
static int has_press(uint8_t kind)
{
    return kind == FOCAL_GESTURE_PRESS || kind == FOCAL_GESTURE_TAP;
}

static int tracking_press(const struct Focal_GestureCandidate *candidate, uint8_t kind)
{
    return kind == FOCAL_GESTURE_PRESS && candidate->state == POSSIBLE && candidate->pressed;
}

static uint8_t kind_of(struct Focal_UI *ui, const struct Focal_GestureCandidate *c)
{
    const struct Focal_GestureAttachment *a = attachment_of(ui, c);
    return a ? a->kind : FOCAL_GESTURE_TAP;
}

/* Whether `c`'s required recognizer still blocks it. */
static int blocked(const struct Focal_Gestures *g, const struct Focal_GestureCandidate *c)
{
    if (c->require == FOCAL_GESTURE_NONE) return 0;
    return g->candidates[c->require].state == POSSIBLE;
}

static int partners(const struct Focal_Gestures *g, unsigned int a, unsigned int b)
{
    return g->candidates[a].together == b || g->candidates[b].together == a;
}

static float pan_slop(struct Focal_UI *ui, const struct Focal_GestureCandidate *c,
                      const struct Focal_Touch *touch)
{
    const struct Focal_GestureAttachment *attachment = attachment_of(ui, c);
    if (!attachment) return 0;
    return touch->pointer ? attachment->pointer_slop : attachment->touch_slop;
}

/* A recognizer that waited for a failure starts at its threshold, so it
 * begins without a jump. */
static void begin_origin(struct Focal_UI *ui, struct Focal_GestureCandidate *c, uint8_t kind)
{
    const struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_Touch *t = primary(g);
    if (kind == FOCAL_GESTURE_EDGE_PAN) return; /* set when ready */
    c->origin_x = t->down_x;
    c->origin_y = t->down_y;
    const float slop = kind == FOCAL_GESTURE_PAN ? pan_slop(ui, c, t) : 0;
    if (slop > 0) {
        const float dx = t->x - t->down_x, dy = t->y - t->down_y;
        const float distance = root_of(dx * dx + dy * dy);
        if (distance > 0) {
            const float fraction = c->waited ? 1 - slop / distance : slop / distance;
            c->origin_x += dx * fraction;
            c->origin_y += dy * fraction;
        }
    } else if (kind == FOCAL_GESTURE_PAN && c->waited) {
        float sign = c->sign < 0 ? -1.0f : 1.0f;
        if (c->axis == 1) c->origin_x = t->x - sign * g->params->pan_threshold;
        else c->origin_y = t->y - sign * g->params->pan_threshold;
    }
}

/* Let ready candidates recognize or begin, nearest first, until nothing
 * changes. */
static void resolve(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    for (;;) {
        unsigned int i, winner = FOCAL_GESTURE_CANDIDATES;
        for (i = 0; i < g->candidate_count; ++i) {
            const struct Focal_GestureCandidate *c = &g->candidates[i];
            if (c->state != POSSIBLE || !c->ready) continue;
            if (c->require != FOCAL_GESTURE_NONE) {
                uint8_t required = g->candidates[c->require].state;
                if (required == POSSIBLE) continue;
                if (required == DONE || required == ACTIVE) {
                    /* The required recognizer won: this one fails below. */
                    continue;
                }
            }
            if (winner == FOCAL_GESTURE_CANDIDATES ||
                c->depth < g->candidates[winner].depth)
                winner = i;
        }
        /* Waiting candidates whose requirement recognized fail. */
        for (i = 0; i < g->candidate_count; ++i) {
            struct Focal_GestureCandidate *c = &g->candidates[i];
            if (c->state == POSSIBLE && c->require != FOCAL_GESTURE_NONE &&
                (g->candidates[c->require].state == DONE ||
                 g->candidates[c->require].state == ACTIVE))
                fail(ui, c);
        }
        if (winner == FOCAL_GESTURE_CANDIDATES) return;
        {
            struct Focal_GestureCandidate *w = &g->candidates[winner];
            uint8_t kind = kind_of(ui, w);
            /* Exclusive: every other candidate fails or is canceled. */
            for (i = 0; i < g->candidate_count; ++i) {
                /* A later second touch can replace a one-finger gesture. */
                if (g->fingers_down == 1 &&
                    kind_of(ui, &g->candidates[i]) == FOCAL_GESTURE_PINCH) continue;
                if (i != winner && !partners(g, i, winner)) cancel(ui, &g->candidates[i]);
            }
            /* What the finger is on takes focus before its recognizer acts. */
            {
                const struct Focal_GestureAttachment *a = attachment_of(ui, w);
                const struct Focal_Touch *t = primary(g);
                if (a) Focal__touchFocus(ui, g->hit_layer, g->hit_element, a->id,
                                         t->down_x, t->down_y);
            }
            if (!continuous(kind)) {
                w->state = DONE;
                w->pressed = 0;
                (void)call(ui, w, FOCAL_GESTURE_RECOGNIZED);
            } else {
                /* BEGAN carries only the report that began it. */
                const struct Focal_Touch *t = primary(g);
                w->state = ACTIVE;
                w->delivered = g->current ? (uint8_t)(g->current - 1u) : t->sample_count;
                begin_origin(ui, w, kind);
                (void)call(ui, w, FOCAL_GESTURE_BEGAN);
            }
        }
        if (g->cancel_requested) return;
    }
}

/* ---- Touch objects ------------------------------------------------------ */

static void add_sample(struct Focal_UI *ui, struct Focal_Touch *t,
                       const struct Focal_TouchReport *r)
{
    struct Focal_Gestures *g = &ui->gestures;
    struct Focal_TouchSample *s;
    if (t->sample_count == FOCAL_FRAME_SAMPLES) {
        /* Deliver what is held before keeping more, so no report is lost
         * to a recognizer that tracks every one. */
        unsigned int i;
        if (t == primary(g)) {
            for (i = 0; i < g->candidate_count; ++i) {
                struct Focal_GestureCandidate *c = &g->candidates[i];
                const uint8_t kind = kind_of(ui, c);
                if (((c->state == ACTIVE && kind != FOCAL_GESTURE_PINCH) || tracking_press(c, kind)) &&
                    c->delivered < t->sample_count)
                    (void)call(ui, c, FOCAL_GESTURE_CHANGED);
                c->delivered = 0;
            }
        }
        t->sample_count = 0;
    }
    s = &t->samples[t->sample_count++];
    s->time = r->time;
    s->time_ms = r->time_ms;
    s->x = t->x;
    s->y = t->y;
    s->velocity_x = Focal_Tracker_velocity(&t->track_x);
    s->velocity_y = Focal_Tracker_velocity(&t->track_y);
    s->phase = r->phase;
    s->timed = r->timed;
}

/* A timed report of a finger on the screen reaches its trackers. One after
 * an untimed report changes no velocity: its interval is unknown. */
static void track(const struct Focal_Gestures *g, struct Focal_Touch *t,
                  const struct Focal_TouchReport *r)
{
    const float ticks_per_second = t->moved_timed ? g->params->clock_per_ms * 1000.0f : 0.0f;
    const float w = g->params->velocity_previous_weight;
    if (!r->timed) return;
    Focal_Tracker_add(&t->track_x, r->x, r->time, r->time_ms, ticks_per_second, w);
    Focal_Tracker_add(&t->track_y, r->y, r->time, r->time_ms, ticks_per_second, w);
}

static void update_touch(struct Focal_Gestures *g, struct Focal_Touch *t,
                         const struct Focal_TouchReport *r)
{
    t->previous_x = t->x;
    t->previous_y = t->y;
    if (r->phase == FOCAL_TOUCH_BEGAN) {
        memset(t, 0, sizeof *t);
        Focal_Tracker_begin(&t->track_x);
        Focal_Tracker_begin(&t->track_y);
        t->down_x = t->x = t->previous_x = r->x;
        t->down_y = t->y = t->previous_y = r->y;
        t->down_time = t->time = t->moved_time = r->time;
        t->pointer = r->pointer;
        track(g, t, r);
        t->timed = t->moved_timed = r->timed;
    } else if (r->phase == FOCAL_TOUCH_MOVED) {
        /* Every report counts, a stationary one included, as UIKit counts
         * each delivered move (CONSTANTS.md "Input velocity"). */
        track(g, t, r);
        t->x = r->x;
        t->y = r->y;
        t->moved_time = r->time;
        t->timed = t->moved_timed = r->timed;
    } else {
        /* A lift keeps the last position: controllers report none. */
        t->timed = r->timed;
    }
    t->time = r->time;
    t->phase = r->phase;
}

/* The finger at the frame's presentation: the two newest timed reports
 * extrapolated by at most prediction_ms; the newest position when the time
 * is unknown or the newest report is untimed. */
static void predict(const struct Focal_Gestures *g, struct Focal_Touch *t)
{
    const uint8_t count = t->track_x.count;
    uint32_t cap;
    t->predicted_x = t->x;
    t->predicted_y = t->y;
    if (!g->presentation || !t->timed || !count ||
        (t->phase != FOCAL_TOUCH_MOVED && t->phase != FOCAL_TOUCH_BEGAN)) return;
    if (t->track_x.time[count - 1u] != t->time) return;
    cap = (uint32_t)(g->params->prediction_ms * g->params->clock_per_ms);
    t->predicted_x = Focal_Tracker_predicted(&t->track_x, g->presentation, cap);
    t->predicted_y = Focal_Tracker_predicted(&t->track_y, g->presentation, cap);
}

/* ---- The gesture -------------------------------------------------------- */

static int find_candidate(const struct Focal_Gestures *g, uint16_t slot)
{
    unsigned int i;
    for (i = 0; i < g->candidate_count; ++i)
        if (g->candidates[i].slot == slot) return (int)i;
    return -1;
}

static void add_candidate(struct Focal_Gestures *g, uint16_t slot, uint8_t depth)
{
    struct Focal_GestureCandidate *c;
    if (find_candidate(g, slot) >= 0 || g->candidate_count == FOCAL_GESTURE_CANDIDATES)
        return;
    c = &g->candidates[g->candidate_count++];
    memset(c, 0, sizeof *c);
    c->slot = slot;
    c->generation = g->attachments[slot].generation;
    c->depth = depth;
    c->state = POSSIBLE;
    c->require = c->together = FOCAL_GESTURE_NONE;
}

/* A child can extend outside an unmasked ancestor's frame. */
static int layer_contains(const struct Focal_LayerTree *tree, uint16_t layer, float x, float y)
{
    struct Focal_LayerMap frame;
    Focal_Layer_frameMap(tree, layer, &frame);
    if (frame.scale_x == 0.0f || frame.scale_y == 0.0f) return 0;
    x = (x - frame.x) / frame.scale_x;
    y = (y - frame.y) / frame.scale_y;
    return x >= 0.0f && x < tree->layers[layer].model.width &&
        y >= 0.0f && y < tree->layers[layer].model.height;
}

static void collect(struct Focal_UI *ui, uint32_t id, uint8_t depth, uint16_t layer)
{
    struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_Touch *t = primary(g);
    unsigned int slot;
    if (!id) return;
    for (slot = 0; slot < g->attachment_capacity; ++slot) {
        const struct Focal_GestureAttachment *a = &g->attachments[slot];
        if (a->id == id && a->kind != FOCAL_GESTURE_HOVER &&
            (a->kind != FOCAL_GESTURE_PINCH || layer == FOCAL_LAYER_NONE ||
             layer_contains(ui->tree, layer, t->down_x, t->down_y)))
            add_candidate(g, (uint16_t)slot, depth);
    }
}

static void hover_call(struct Focal_UI *ui, uint16_t slot, uint16_t generation,
                      uint8_t phase, float x, float y)
{
    struct Focal_Gestures *g = &ui->gestures;
    if (slot >= g->attachment_capacity) return;
    struct Focal_GestureAttachment *a = &g->attachments[slot];
    if (!a->id || a->generation != generation || a->kind != FOCAL_GESTURE_HOVER || !a->action) return;
    struct Focal_Gesture view = {0};
    view.kind = FOCAL_GESTURE_HOVER;
    view.phase = phase;
    view.handle = slot;
    view.attached = a->id;
    view.x = x;
    view.y = y;
    local_point(ui, a, x, y, &view.local_x, &view.local_y);
    view.time_ms = ui->now_ms;
    (void)a->action(a->context, &view);
}

void Focal_Gesture_hover(struct Focal_UI *ui, float x, float y, int inside)
{
    struct Focal_Gestures *g = &ui->gestures;
    uint16_t next = FOCAL_GESTURE_NONE, layer = FOCAL_LAYER_NONE;
    uint32_t element = 0;
    if (inside) {
        float local_x = 0.0f, local_y = 0.0f;
        layer = Focal_Layer_hitTest(ui->tree, x, y, &local_x, &local_y);
        if (layer != FOCAL_LAYER_NONE)
            element = Focal_Layer_hitRegion(ui->tree, layer, local_x, local_y);
        for (;;) {
            uint32_t id = element ? element :
                (layer != FOCAL_LAYER_NONE && layer < ui->tree->count ? ui->tree->layers[layer].model.id : 0);
            for (unsigned int i = 0; id && i < g->attachment_capacity; ++i) {
                struct Focal_GestureAttachment *a = &g->attachments[i];
                if (a->id == id && a->kind == FOCAL_GESTURE_HOVER) { next = (uint16_t)i; break; }
            }
            if (next != FOCAL_GESTURE_NONE || layer == FOCAL_LAYER_NONE || layer >= ui->tree->count) break;
            if (element) element = 0;
            else layer = ui->tree->layers[layer].model.parent;
        }
    }
    uint16_t previous = g->hovered_slot, generation = g->hovered_generation;
    int same = next != FOCAL_GESTURE_NONE && next == previous &&
        next < g->attachment_capacity && g->attachments[next].generation == generation;
    g->hovered_slot = next;
    g->hovered_generation = next == FOCAL_GESTURE_NONE ? 0 : g->attachments[next].generation;
    if (!same && previous != FOCAL_GESTURE_NONE)
        hover_call(ui, previous, generation, FOCAL_GESTURE_ENDED, x, y);
    if (next != FOCAL_GESTURE_NONE)
        hover_call(ui, next, g->hovered_generation, FOCAL_GESTURE_CHANGED, x, y);
}

/* Hit test the first finger and gather the recognizers along its chain. */
static void begin_gesture(struct Focal_UI *ui, const struct Focal_Touch *t)
{
    struct Focal_Gestures *g = &ui->gestures;
    struct Focal_LayerTree *tree = ui->tree;
    float local_x = 0.0f, local_y = 0.0f, delay = 0.0f;
    uint16_t layer = Focal_Layer_hitTest(tree, t->x, t->y, &local_x, &local_y);
    uint8_t depth = 0, holds = 0, holding = 0;
    unsigned int i, j, kept = 0;
    g->candidate_count = 0;
    g->hit_layer = layer;
    g->hit_element = layer != FOCAL_LAYER_NONE ?
        Focal_Layer_hitRegion(tree, layer, local_x, local_y) : 0;
    if (g->hit_element) collect(ui, g->hit_element, depth++, FOCAL_LAYER_NONE);
    for (; layer != FOCAL_LAYER_NONE && layer < tree->count; layer = tree->layers[layer].model.parent)
        collect(ui, tree->layers[layer].model.id, depth++, layer);
    /* Each candidate decides whether it takes part. */
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        const struct Focal_GestureAttachment *a = attachment_of(ui, c);
        int receives = a != 0;
        if (receives && a->kind == FOCAL_GESTURE_EDGE_PAN) {
            float x, y;
            local_point(ui, a, t->x, t->y, &x, &y);
            receives = x >= 0.0f && x < g->params->edge_width;
        }
        if (receives) receives = call(ui, c, FOCAL_GESTURE_SHOULD_RECEIVE);
        if (receives == FOCAL_GESTURE_RECEIVE_HOLDS_CONTENT &&
            a->kind == FOCAL_GESTURE_PAN && (a->flags & FOCAL_GESTURE_DELAYS_CONTENT) &&
            (!holding || c->depth > holds)) {
            holds = c->depth;
            holding = 1;
        }
        if (receives) g->candidates[kept++] = *c;
    }
    g->candidate_count = (uint8_t)kept;
    /* A scroll view caught moving keeps the touch from its content, and from
     * the taps around it: with the row's tap gone, the dismiss tap of the
     * sheet that holds the list would win and close it. */
    if (holding) cancel_content(ui, UINT8_MAX);
    /* Relations, as candidate indices. */
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        const struct Focal_GestureAttachment *a = attachment_of(ui, c);
        int index;
        if (!a) continue;
        if (a->require != FOCAL_GESTURE_NONE &&
            (index = find_candidate(g, a->require)) >= 0) c->require = (uint16_t)index;
        if (a->together != FOCAL_GESTURE_NONE &&
            (index = find_candidate(g, a->together)) >= 0) c->together = (uint16_t)index;
    }
    /* A screen-edge pan makes the pans nearer than it wait for its failure. */
    for (i = 0; i < g->candidate_count; ++i) {
        if (kind_of(ui, &g->candidates[i]) != FOCAL_GESTURE_EDGE_PAN) continue;
        for (j = 0; j < g->candidate_count; ++j) {
            struct Focal_GestureCandidate *c = &g->candidates[j];
            if (kind_of(ui, c) == FOCAL_GESTURE_PAN && c->depth <= g->candidates[i].depth &&
                c->require == FOCAL_GESTURE_NONE)
                c->require = (uint16_t)i;
        }
    }
    /* An enclosing pan can decide first without a pass-time dependency on
     * descendants that may be laid out separately or replaced later. */
    for (i = 0; i < g->candidate_count; ++i) {
        const struct Focal_GestureAttachment *a = attachment_of(ui, &g->candidates[i]);
        if (!a || a->kind != FOCAL_GESTURE_PAN ||
            !(a->flags & FOCAL_GESTURE_ANCESTOR_PAN_FIRST)) continue;
        for (j = 0; j < g->candidate_count; ++j) {
            struct Focal_GestureCandidate *c = &g->candidates[j];
            if (kind_of(ui, c) == FOCAL_GESTURE_PAN && c->depth < g->candidates[i].depth &&
                c->require == FOCAL_GESTURE_NONE)
                c->require = (uint16_t)i;
        }
    }
    /* Feedback under a scroll view starts after its content delay. */
    for (i = 0; i < g->candidate_count; ++i) {
        const struct Focal_GestureAttachment *a = attachment_of(ui, &g->candidates[i]);
        if (a && a->kind == FOCAL_GESTURE_PAN && (a->flags & FOCAL_GESTURE_DELAYS_CONTENT))
            delay = g->params->content_touch_delay_ms;
        (void)a;
    }
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        float wait = 0.0f;
        if (!has_press(kind_of(ui, c))) continue;
        for (j = 0; j < g->candidate_count; ++j) {
            const struct Focal_GestureAttachment *a = attachment_of(ui, &g->candidates[j]);
            if (a && a->kind == FOCAL_GESTURE_PAN && (a->flags & FOCAL_GESTURE_DELAYS_CONTENT) &&
                g->candidates[j].depth > c->depth) {
                wait = delay;
                c->content = 1;
            }
        }
        c->press_time = t->down_time + (uint32_t)(wait * g->params->clock_per_ms);
    }
}

/* Time passing with the finger where it is: presses and long presses. */
static void deadlines(struct Focal_UI *ui, uint32_t now)
{
    struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_Touch *t = primary(g);
    unsigned int i;
    int changed = 0;
    if (!g->active || g->cancel_requested) return;
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        uint8_t kind = kind_of(ui, c);
        if (c->state != POSSIBLE) continue;
        const struct Focal_GestureAttachment *a = attachment_of(ui, c);
        float duration = a && a->duration_ms > 0.0f ? a->duration_ms : g->params->long_press_ms;
        if (kind == FOCAL_GESTURE_TAP && !c->content &&
            due(now, t->down_time + (uint32_t)(g->params->tap_max_ms * g->params->clock_per_ms))) {
            fail(ui, c);
            changed = 1;
        } else if (has_press(kind) && !c->pressed && due(now, c->press_time)) {
            c->pressed = 1;
            if (kind == FOCAL_GESTURE_PRESS) begin_origin(ui, c, kind);
            (void)call(ui, c, FOCAL_GESTURE_PRESSED);
        } else if (kind == FOCAL_GESTURE_LONG_PRESS && !c->ready &&
                   due(now, t->down_time + (uint32_t)(duration * g->params->clock_per_ms))) {
            c->ready = 1;
            changed = 1;
        }
    }
    if (changed) resolve(ui);
}

/* A pan's own test: movement along either axis reached the threshold and
 * its component accepts the direction. */
static void test_pan(struct Focal_UI *ui, struct Focal_GestureCandidate *c)
{
    const struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_Touch *t = primary(g);
    float dx = t->x - t->down_x, dy = t->y - t->down_y;
    float threshold = g->params->pan_threshold;
    const float slop = pan_slop(ui, c, t);
    if (slop > 0) {
        if (dx * dx + dy * dy < slop * slop) return;
    } else if (magnitude(dx) + 0.001f < threshold && magnitude(dy) + 0.001f < threshold) return;
    c->axis = magnitude(dx) > magnitude(dy) + 0.001f ? 1 : 2;
    c->sign = (int8_t)((c->axis == 1 ? dx : dy) < 0.0f ? -1 : 1);
    c->origin_x = t->down_x;
    c->origin_y = t->down_y;
    if (!call(ui, c, FOCAL_GESTURE_SHOULD_BEGIN)) {
        fail(ui, c);
        return;
    }
    c->ready = 1;
    c->waited = blocked(g, c);
}

/* A screen-edge pan: vertical travel beyond the corridor, which narrows
 * with contact time, fails it; horizontal travel beyond its threshold
 * first begins it, from the previous report's position. */
static void test_edge(struct Focal_UI *ui, struct Focal_GestureCandidate *c)
{
    const struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_GestureParams *p = g->params;
    const struct Focal_Touch *t = primary(g);
    float dx = t->x - t->down_x, dy = t->y - t->down_y;
    float age = elapsed_ms(g, t->time, t->down_time);
    float limit = p->edge_corridor * (1.0f - age / p->edge_corridor_ms);
    if (limit < p->edge_corridor_floor) limit = p->edge_corridor_floor;
    if (magnitude(dy) > limit) {
        fail(ui, c);
        return;
    }
    if (magnitude(dx) <= p->edge_threshold + 0.001f) return;
    c->axis = 1;
    c->sign = (int8_t)(dx < 0.0f ? -1 : 1);
    c->origin_x = t->previous_x;
    c->origin_y = t->previous_y;
    if (!call(ui, c, FOCAL_GESTURE_SHOULD_BEGIN)) {
        fail(ui, c);
        return;
    }
    c->ready = 1;
}

/* A scroll view's pan that passed its threshold takes the touch from the
 * taps on its content, even while it waits to begin
 * (canCancelContentTouches). */
static void cancel_content(struct Focal_UI *ui, uint8_t depth)
{
    struct Focal_Gestures *g = &ui->gestures;
    unsigned int i;
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        if (has_press(kind_of(ui, c)) && c->depth <= depth) fail(ui, c);
    }
}

static void moved(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_Touch *t = primary(g);
    float dx = t->x - t->down_x, dy = t->y - t->down_y;
    float squared = dx * dx + dy * dy;
    unsigned int i;
    for (i = 0; i < g->candidate_count && !g->cancel_requested; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        const struct Focal_GestureAttachment *a = attachment_of(ui, c);
        if (c->state != POSSIBLE) continue;
        if (!a) { c->state = FAILED; continue; }
        switch (a->kind) {
        case FOCAL_GESTURE_TAP:
            if (!c->content && squared > g->params->tap_movement * g->params->tap_movement)
                fail(ui, c);
            break;
        case FOCAL_GESTURE_LONG_PRESS:
            if (!c->ready && squared > g->params->long_press_slop * g->params->long_press_slop)
                fail(ui, c);
            break;
        case FOCAL_GESTURE_PAN:
            if (!c->ready) {
                test_pan(ui, c);
                if (c->ready && (a->flags & FOCAL_GESTURE_DELAYS_CONTENT))
                    cancel_content(ui, c->depth);
            }
            break;
        case FOCAL_GESTURE_EDGE_PAN:
            if (!c->ready) test_edge(ui, c);
            break;
        default:
            break;
        }
    }
    if (!g->cancel_requested) resolve(ui);
}

static void lifted(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    unsigned int i;
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        uint8_t kind = kind_of(ui, c);
        if (c->state != POSSIBLE) continue;
        if (kind == FOCAL_GESTURE_TAP) c->ready = 1;
        else if (!c->ready) fail(ui, c);
    }
    resolve(ui);
    for (i = 0; i < g->candidate_count && !g->cancel_requested; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        if (c->state == POSSIBLE) fail(ui, c);
        else if (c->state == ACTIVE) {
            c->state = DONE;
            (void)call(ui, c, FOCAL_GESTURE_ENDED);
        }
    }
}

static void end_gesture(struct Focal_Gestures *g)
{
    g->active = 0;
    g->candidate_count = 0;
    g->cancel_requested = 0;
    g->pinch_start_squared = 0.0f;
    g->pinch_changed = 0;
}

static void apply_cancel(struct Focal_UI *ui)
{
    struct Focal_Gestures *g = &ui->gestures;
    if (!g->cancel_requested) return;
    /* Cancel before marking, so calls made from here run normally. */
    g->cancel_requested = 0;
    cancel_all(ui);
    g->candidate_count = 0;
    g->ignoring = 1;
}

void Focal_Gesture_cancel()
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_Gestures *g = &ui->gestures;
    if (!g->active) return;
    g->cancel_requested = 1;
    if (!g->running) apply_cancel(ui);
}

static int hit_attachment(const struct Focal_LayerTree *tree, uint16_t layer,
                          uint32_t region, uint32_t id, float x, float y)
{
    if (region == id) return 1;
    for (; layer != FOCAL_LAYER_NONE && layer < tree->count; layer = tree->layers[layer].model.parent)
        if (tree->layers[layer].model.id == id) return layer_contains(tree, layer, x, y);
    return 0;
}

static void second_touch(struct Focal_UI *ui, const struct Focal_TouchReport *r)
{
    struct Focal_Gestures *g = &ui->gestures;
    const struct Focal_LayerTree *tree = ui->tree;
    float local_x, local_y;
    float distance_squared = pinch_distance_squared(g);
    uint16_t layer = Focal_Layer_hitTest(tree, r->x, r->y, &local_x, &local_y);
    uint32_t region = layer != FOCAL_LAYER_NONE ?
        Focal_Layer_hitRegion(tree, layer, local_x, local_y) : 0;
    int ready = 0;
    unsigned int i;

    /* Every one-finger recognizer stops when a second finger lands. */
    for (i = 0; i < g->candidate_count; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        const struct Focal_GestureAttachment *a = attachment_of(ui, c);
        if (c->state == POSSIBLE && a && a->kind == FOCAL_GESTURE_PINCH &&
            distance_squared > 0.0f && hit_attachment(tree, layer, region, a->id, r->x, r->y)) {
            c->ready = 1;
            ready = 1;
        } else {
            cancel(ui, c);
        }
    }
    if (r->stock_contact_held && r->stock_contact_decide &&
        !r->stock_contact_decide(r->stock_contact_context, r->stock_contact_identity,
                                 ready && !g->cancel_requested))
        ready = 0;
    if (!ready || g->cancel_requested) {
        g->ignoring = 1;
        return;
    }
    g->pinch_start_squared = distance_squared;
    resolve(ui);
}

static void report(struct Focal_UI *ui, const struct Focal_TouchReport *r)
{
    struct Focal_Gestures *g = &ui->gestures;
    struct Focal_Touch *t;
    int down;
    if (r->finger >= FOCAL_FINGERS || !r->phase || r->phase > FOCAL_TOUCH_CANCELED) return;
    t = &g->fingers[r->finger];
    down = t->phase == FOCAL_TOUCH_BEGAN || t->phase == FOCAL_TOUCH_MOVED;
    if (r->phase == FOCAL_TOUCH_BEGAN ? down : !down) return;
    g->call_ms = r->time_ms;
    g->current = 0;
    if (r->phase == FOCAL_TOUCH_BEGAN && !g->active) {
        g->primary = r->finger;
        g->ignoring = 0;
    }
    /* Time passes up to this report with the finger where it was. */
    if (g->active && r->finger == g->primary) deadlines(ui, r->time);
    update_touch(g, t, r);
    add_sample(ui, t, r);
    if (r->finger == g->primary) g->current = t->sample_count;
    if (r->phase == FOCAL_TOUCH_BEGAN) {
        ++g->fingers_down;
        if (!g->active) {
            g->active = 1;
            begin_gesture(ui, t);
            if (r->stock_contact_held && r->stock_contact_decide &&
                !r->stock_contact_decide(r->stock_contact_context,
                                         r->stock_contact_identity,
                                         g->candidate_count != 0)) {
                cancel_all(ui);
                g->candidate_count = 0;
                g->ignoring = 1;
            }
            deadlines(ui, r->time);
        } else if (!g->ignoring) {
            second_touch(ui, r);
        }
    } else if (!g->ignoring && g->pinch_start_squared > 0.0f) {
        if (r->phase == FOCAL_TOUCH_MOVED)
            g->pinch_changed |= t->x != t->previous_x || t->y != t->previous_y;
        else {
            if (r->phase == FOCAL_TOUCH_ENDED) lifted(ui);
            else cancel_all(ui);
            g->ignoring = 1;
        }
    } else if (g->active && r->finger == g->primary && !g->ignoring) {
        if (r->phase == FOCAL_TOUCH_MOVED) moved(ui);
        else if (r->phase == FOCAL_TOUCH_ENDED) lifted(ui);
        else { cancel_all(ui); g->ignoring = 1; }
    }
    g->current = 0;
    apply_cancel(ui);
    if (r->phase == FOCAL_TOUCH_ENDED || r->phase == FOCAL_TOUCH_CANCELED) {
        if (g->fingers_down) --g->fingers_down;
        if (!g->fingers_down) end_gesture(g);
    }
}

void Focal_Gesture_frame(struct Focal_UI *ui, const struct Focal_TouchFrame *frame)
{
    struct Focal_Gestures *g = &ui->gestures;
    struct Focal_TouchReport r;
    unsigned int i;
    int result;
    if (!frame || !frame->input || !frame->input->read || !frame->params) return;
    g->params = frame->params;
    g->now = frame->now;
    g->presentation = frame->presentation;
    g->running = 1;
    for (i = 0; i < FOCAL_FINGERS; ++i) g->fingers[i].sample_count = 0;
    for (i = 0; i < g->candidate_count; ++i) g->candidates[i].delivered = 0;
    for (;;) {
        memset(&r, 0, sizeof r);
        result = frame->input->read(frame->input->context, &r);
        if (!result) break;
        if (result < 0) {
            /* Lost reports: the gesture cannot continue. */
            g->call_ms = frame->now_ms;
            cancel_all(ui);
            for (i = 0; i < FOCAL_FINGERS; ++i) g->fingers[i].phase = 0;
            g->fingers_down = 0;
            end_gesture(g);
            continue;
        }
        report(ui, &r);
    }
    g->call_ms = frame->now_ms;
    if (g->active && frame->now) deadlines(ui, frame->now);
    for (i = 0; i < FOCAL_FINGERS; ++i) predict(g, &g->fingers[i]);
    /* One call per frame for each tracking recognizer with something new. */
    for (i = 0; g->active && i < g->candidate_count && !g->cancel_requested; ++i) {
        struct Focal_GestureCandidate *c = &g->candidates[i];
        const struct Focal_GestureAttachment *a = attachment_of(ui, c);
        if (!a || (c->state != ACTIVE && !tracking_press(c, a->kind))) continue;
        if (a->kind == FOCAL_GESTURE_PINCH ? g->pinch_changed :
            c->delivered < primary(g)->sample_count || is_pan(a->kind))
            (void)call(ui, c, FOCAL_GESTURE_CHANGED);
    }
    g->pinch_changed = 0;
    g->running = 0;
    release_retired(ui);
    apply_cancel(ui);
    release_empty(ui);
}

int Focal_Touch_down()
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    return ui->gestures.fingers_down != 0;
}

const struct Focal_Touch *Focal_Touch(unsigned int index)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    const struct Focal_Touch *t;
    if (index >= FOCAL_FINGERS) return 0;
    t = &ui->gestures.fingers[index];
    return t->phase == FOCAL_TOUCH_BEGAN || t->phase == FOCAL_TOUCH_MOVED ? t : 0;
}
