#ifndef FM_FOCAL_HOST_FIXTURE_H
#define FM_FOCAL_HOST_FIXTURE_H

/* A synthetic camera under the Focal host, for checks: nothing happens until
 * the check says so. Its parts are stock's state (what is recorded or being
 * shot), a work queue, a clock and a display. */
#include "../../include/fm_focal_host.h"

struct FM_FocalFixture {
    /* What the camera is. */
    unsigned int now_ms;
    unsigned int capabilities;         /* bits 1u << enum FM_FocalCapability */
    int shooting, recorded;
    int refuse_posts;                  /* the work queue is full */
    int refuse_storage;                /* no buffer is free */
    int drawing_stuck;                 /* frames are asked for, never drawn */
    int step_timer;                    /* the posted step has a timer */
    int preempts;                      /* posted work runs before its post returns */
    int leaves_late;                   /* a layer that hid is still on the panel */
    unsigned int full_press;           /* a layout's n-th look finds a full press; 0 for none */
    int glyphs_arrived;                /* until the next layout reads them */
    /* What the host did. */
    unsigned int steps, frames, shows, hides, closes, logs, releases, layouts;
    int last_error;                    /* the value of the last log line */
    int blocks;                        /* buffers and allocations held */
    unsigned int wake_ms;              /* the armed delayed step, from when it was asked */
    int wake_armed;
    unsigned int timer_ms;             /* the posted step's timer, from when it was set */
    unsigned int injected;             /* the last stock key injected */
    unsigned int stock_released;       /* the last key cleared in stock's held flags */
};
extern struct FM_FocalFixture FM_FocalFixture;

/* Run posted work and draw what was asked for until nothing is left; how many
 * jobs ran. Stops after `limit` jobs. */
unsigned int FM_FocalFixture_run(unsigned int limit);
/* The posted step's timer ends. */
void FM_FocalFixture_timer(void);
/* One key event through the host's filter, with its result reported; 1 when
 * the host took it. */
int FM_FocalFixture_key(unsigned int key, unsigned int phase);
/* Stock's teardown calls what the host holds: 1 while it is busy. */
int FM_FocalFixture_teardown(void);

#endif
