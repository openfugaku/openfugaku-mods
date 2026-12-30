#ifndef FOCAL_SCROLL_SAMPLE_H
#define FOCAL_SCROLL_SAMPLE_H

/* A scroll view's flights run without the toolkit, the way the runtime runs
 * them, for checks and previews that drive struct Focal_ScrollPhysics
 * alone: each view has a model and a presented animation table, with one
 * record of its offset and one of its indicator's opacity. An advance hands
 * a flight asked for to the model, commits, steps the presented table to
 * the frame's time, commits again and reports what it shows to the
 * physics, as a UI step after a drawn frame does. Header-only: each check
 * has its own tables. */

#include "../../motion/include/focal_animation_table.h"
#include "focal_scroll_physics.h"

#include <string.h>

#define FOCAL_SCROLL_SAMPLE_VIEWS 8u
#define FOCAL_SCROLL_SAMPLE_OFFSET 1u
#define FOCAL_SCROLL_SAMPLE_OPACITY 2u

struct Focal_ScrollSampleTables {
    const struct Focal_ScrollPhysics *view;
    struct Focal_AnimationTable model, presented;
    double last_ms;      /* the last step */
    double faded_from;   /* the indicator flight's start, once asked for */
    unsigned char opacity_flying;
    struct Focal_AnimationRecord records[2][2];
    struct Focal_AnimationBinding bindings[2][1];
};

static struct Focal_ScrollSampleTables Focal_ScrollSample_tables[FOCAL_SCROLL_SAMPLE_VIEWS];

static inline void Focal_ScrollSample_begin(struct Focal_ScrollSampleTables *t,
                                            const struct Focal_ScrollPhysics *view)
{
    memset(t, 0, sizeof *t);
    (void)Focal_AnimationTable_move(&t->model, t->records[0], 2, t->bindings[0], 1);
    (void)Focal_AnimationTable_move(&t->presented, t->records[1], 2, t->bindings[1], 1);
    t->view = view;
}

/* The view's tables, cleared for a view that has none yet (or that a
 * Focal_ScrollPhysics_reset started over). */
static inline struct Focal_ScrollSampleTables *Focal_ScrollSample_of(
    const struct Focal_ScrollPhysics *view)
{
    unsigned int i, free_slot = FOCAL_SCROLL_SAMPLE_VIEWS;
    for (i = 0; i < FOCAL_SCROLL_SAMPLE_VIEWS; ++i) {
        if (Focal_ScrollSample_tables[i].view == view) return &Focal_ScrollSample_tables[i];
        if (!Focal_ScrollSample_tables[i].view && free_slot == FOCAL_SCROLL_SAMPLE_VIEWS)
            free_slot = i;
    }
    if (free_slot == FOCAL_SCROLL_SAMPLE_VIEWS) free_slot = 0;
    Focal_ScrollSample_begin(&Focal_ScrollSample_tables[free_slot], view);
    return &Focal_ScrollSample_tables[free_slot];
}

/* Forget every view's tables: a check that reuses a view's storage for a
 * new scenario calls this after its Focal_ScrollPhysics_reset. */
static inline void Focal_ScrollSample_forget(const struct Focal_ScrollPhysics *view)
{
    unsigned int i;
    for (i = 0; i < FOCAL_SCROLL_SAMPLE_VIEWS; ++i)
        if (Focal_ScrollSample_tables[i].view == view)
            memset(&Focal_ScrollSample_tables[i], 0, sizeof Focal_ScrollSample_tables[0]);
}

/* A clock that runs backward starts a new scenario with fresh tables. */
static inline struct Focal_ScrollSampleTables *Focal_ScrollSample_at(
    const struct Focal_ScrollPhysics *view, double now_ms)
{
    struct Focal_ScrollSampleTables *t = Focal_ScrollSample_of(view);
    if (now_ms < t->last_ms) Focal_ScrollSample_begin(t, view);
    return t;
}

static inline void Focal_ScrollSample_commit(struct Focal_ScrollSampleTables *t)
{
    (void)Focal_AnimationTable_commit(&t->presented, &t->model, 0, 0);
}

/* Hand over a flight the physics asked for, and keep the opacity's record
 * at 1 while the offset moves and on its fade once it rests. */
static inline void Focal_ScrollSample_request(struct Focal_ScrollPhysics *view,
                                              struct Focal_ScrollSampleTables *t)
{
    struct Focal_Flight flight;
    if (Focal_ScrollPhysics_takeFlight(view, &flight))
        (void)Focal_AnimationTable_fly(&t->model, FOCAL_SCROLL_SAMPLE_OFFSET, &flight);
    if (Focal_ScrollPhysics_indicatorFlight(view, &flight)) {
        if (!t->opacity_flying || t->faded_from != flight.start_ms) {
            (void)Focal_AnimationTable_fly(&t->model, FOCAL_SCROLL_SAMPLE_OPACITY, &flight);
            t->faded_from = flight.start_ms;
            t->opacity_flying = 1;
        }
    } else if (t->opacity_flying) {
        (void)Focal_AnimationTable_stop(&t->presented, &t->model, FOCAL_SCROLL_SAMPLE_OPACITY,
                                        t->last_ms, 0, 0);
        t->opacity_flying = 0;
    }
}

/* Draw a frame shown at `now_ms` and report it: nonzero while the offset is
 * still changing. */
static inline int Focal_ScrollSample_advance(struct Focal_ScrollPhysics *view, double now_ms)
{
    struct Focal_ScrollSampleTables *t = Focal_ScrollSample_at(view, now_ms);
    struct Focal_AnimationValue value;
    int moving;
    Focal_ScrollSample_request(view, t);
    Focal_ScrollSample_commit(t);
    if (now_ms > t->last_ms) {
        (void)Focal_AnimationTable_step(&t->presented, now_ms, 0, 0);
        t->last_ms = now_ms;
    }
    Focal_ScrollSample_commit(t);
    moving = Focal_ScrollPhysics_shown(
        view, Focal_AnimationTable_value(&t->model, FOCAL_SCROLL_SAMPLE_OFFSET, &value) ?
            &value : 0, now_ms);
    /* The UI step that saw the rest asks for the indicator's fade. */
    Focal_ScrollSample_request(view, t);
    Focal_ScrollSample_commit(t);
    return moving;
}

/* A finger touched the view (Focal_ScrollPhysics_catch): a fling within
 * range stops where the last frame showed it. Returns what catch did. */
static inline int Focal_ScrollSample_catch(struct Focal_ScrollPhysics *view)
{
    struct Focal_ScrollSampleTables *t = Focal_ScrollSample_of(view);
    const int caught = Focal_ScrollPhysics_catch(view);
    float value = view->offset;
    if (caught == 2) {
        (void)Focal_AnimationTable_stop(&t->presented, &t->model, FOCAL_SCROLL_SAMPLE_OFFSET,
                                        t->last_ms, &value, 0);
        Focal_ScrollPhysics_caught(view, value);
    }
    return caught;
}

/* The indicator at `now_ms`: its frame from the offset, and its opacity 1
 * while the offset moves, then the fade's record stepped to `now_ms`. */
static inline struct Focal_ScrollIndicator Focal_ScrollSample_indicator(
    struct Focal_ScrollPhysics *view, float viewport_length, float min_length, float inset,
    double now_ms)
{
    struct Focal_ScrollSampleTables *t = Focal_ScrollSample_at(view, now_ms);
    struct Focal_ScrollIndicator indicator =
        Focal_ScrollPhysics_indicator(view, viewport_length, min_length, inset);
    struct Focal_AnimationValue value;
    if (indicator.opacity > 0.0f || view->max_offset <= 0.0f) return indicator;
    Focal_ScrollSample_request(view, t);
    Focal_ScrollSample_commit(t);
    if (now_ms > t->last_ms) {
        (void)Focal_AnimationTable_step(&t->presented, now_ms, 0, 0);
        t->last_ms = now_ms;
    }
    Focal_ScrollSample_commit(t);
    if (t->opacity_flying &&
        Focal_AnimationTable_value(&t->model, FOCAL_SCROLL_SAMPLE_OPACITY, &value))
        indicator.opacity = value.value;
    return indicator;
}

static inline int Focal_ScrollSample_indicatorAnimating(struct Focal_ScrollPhysics *view,
                                                        double now_ms)
{
    return Focal_ScrollSample_indicator(view, view->viewport, 0.0f, 0.0f, now_ms).opacity > 0.0f;
}

#endif
