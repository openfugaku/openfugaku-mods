#ifndef FOCAL_ANIMATION_HOST_H
#define FOCAL_ANIMATION_HOST_H

/* What the runtime does with the toolkit's animation table, for host checks
 * that run Focal_frame on one layer tree: once a frame is laid out, commit
 * the table and step it to the time the frame is shown, writing the bound
 * layer properties into the tree the check reads. */

#include "focal_ui.h"

enum {
    FOCAL_HOST_DREW = 1 << 0,  /* the step wrote a layer property */
    /* The table needs another frame: a record moves, or a UI step must run
     * an owner whose flight ended. */
    FOCAL_HOST_MORE = 1 << 1,
    /* Nothing moves, but a flight starts at Focal_animationHostWakeMs: a
     * host may sleep until then, as the runtime does. */
    FOCAL_HOST_WAITING = 1 << 2,
};

static double Focal_animationHostWakeMs;

static inline int Focal_animationHostDraw(struct Focal_UI *ui, struct Focal_LayerTree *tree,
                                          double now_ms)
{
    int moving = 0;
    int queued = Focal_animationCommit(ui, &moving);
    const struct Focal_AnimationStep step =
        Focal_animationStep(ui, now_ms, Focal_animationApplyLayer, tree);
    /* The runtime commits alone after a draw that ended a flight, so its
     * owner runs in the next UI step. */
    if (step.notify) queued |= Focal_animationCommit(ui, &moving);
    const int more = queued || step.moving;
    Focal_animationHostWakeMs = step.wake_ms;
    return (step.moving || step.notify ? FOCAL_HOST_DREW : 0) | (more ? FOCAL_HOST_MORE : 0) |
        (!more && step.waiting ? FOCAL_HOST_WAITING : 0);
}

#endif
