#ifndef FM_FRAME_CREW_H
#define FM_FRAME_CREW_H

#include <stdint.h>
#include "fm_row_crew.h"

/* Threads that live for one frame. begin makes them on stacks the caller lends and returns when each one runs on its
 * core; end makes every one return, removes it and answers whether none is left, so the caller knows whether the stacks
 * (and whatever else the threads used) may go back. One crew object belongs to one user, which runs one frame at a
 * time; it is zero at start-up. All calls but giveWay come from the task that began the frame. */

#define FM_FRAME_CREW_MEMBERS 4u

struct FM_FrameCrew {
    _Alignas(64) uint32_t storage[4u * 80u + 64u];     /* the provider's control blocks */
};

struct FM_FrameCrewPlan {
    void *stacks;                                       /* members x stack_bytes, 8-byte aligned */
    uint32_t stack_bytes;
    uint32_t members;                                   /* at most FM_FRAME_CREW_MEMBERS, and the cores there are */
    uint32_t own_core;                                  /* 1: the first member shares the caller's core (the caller only waits) */
    const char *const *names;                           /* one per member; static storage */
    void (*leave)(void *context, uint32_t member);      /* each member's last act, or 0 */
    void *context;
    uint32_t wait_ticks;                                /* kernel ticks FM_FrameCrew_wait gives a member; 0: the provider's 30 s */
};

/* The members that work: plan->members, fewer when the system refused a thread, 0 when a made one never reported
 * (end is due in every case). */
uint32_t FM_FrameCrew_begin(struct FM_FrameCrew *, const struct FM_FrameCrewPlan *);
/* Members 0 up to `count` each run work(context, member) once. Then wait for them, a bounded time: 0 when one did not
 * finish, and no member of this crew is ever made again. */
void FM_FrameCrew_wake(struct FM_FrameCrew *, uint32_t count, void (*work)(void *context, uint32_t member), void *context);
int FM_FrameCrew_wait(struct FM_FrameCrew *, uint32_t count);
/* From now on, until the frame ends, wait gives a member this many kernel ticks instead of the plan's. */
void FM_FrameCrew_limit(struct FM_FrameCrew *, uint32_t wait_ticks);
/* For a member, between steps: once per kernel tick it sleeps a tick when a camera thread of its priority or lower is
 * ready and kept off this core. 1 when it slept. */
uint32_t FM_FrameCrew_giveWay(struct FM_FrameCrew *, uint32_t member);
/* For a member with nothing to do: sleeps a tick. */
void FM_FrameCrew_rest(void);
/* 1 when no thread of the frame is left, whatever it was doing: none runs another instruction. 0: one could not be
 * removed; keep the stacks for good. Ask once a frame: a second call has no thread to look for and answers 1. */
uint32_t FM_FrameCrew_end(struct FM_FrameCrew *);

/* The members as a lib/row-crew crew: each takes the next row until none is left, giving way in between, but not while it
 * holds a row nor when there are no more rows left than members: the others would only wait for it. Lane = member. */
struct FM_FrameCrewRows {
    struct FM_RowCrew crew;                             /* pass &rows.crew */
    struct FM_FrameCrew *threads;
    uint32_t members;
    FM_RowWork work;
    uint32_t rows, next, stopped;
    uint32_t slept[FM_FRAME_CREW_MEMBERS];              /* ticks given away, per member, since it was set up */
    _Alignas(8) uint32_t job[FM_ROW_JOB_BYTES / 4u];
};
/* `rows` stays where it is while the threads live: static, or in the frame's block. */
void FM_FrameCrew_rows(struct FM_FrameCrewRows *rows, struct FM_FrameCrew *, uint32_t members);

#endif
