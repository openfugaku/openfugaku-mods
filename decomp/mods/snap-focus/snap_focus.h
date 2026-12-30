/* Snap-focus engine, distance choice and persisted settings. The lens, its
 * units and the mark on the display belong to lib/focus (fm_focus_preset.h).
 * Diagnostic log offsets are retained for the recorded patch comparisons;
 * runtime offsets used by walkthroughs are emitted by the target compiler. */
#ifndef SNAP_FOCUS_H
#define SNAP_FOCUS_H

#include <limits.h>
#include "fm_control_hold.h"
#include "fm_focus_preset.h"
#include "fm_focus_preset_target.h"
#include "x70_settings.h"

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif
#define BARRIER() __sync_synchronize()

/* ---------------------------------------------------------- mod state */

/* The UI task owns action state. Timer callbacks publish generation counters
 * and post UI work; they never perform lens requests. */
struct snap_runtime {
    unsigned int pending, held, key;
    unsigned int ov_started, ov_fired, ov_handle;
    unsigned int ov_shown_column, ov_shown_row;
    unsigned int p2_pending, p2_started, p2_fired, p2_handle;
    unsigned int dt_open, dt_started, dt_fired, dt_candidate;
    int last_start;
    unsigned int last_dir, snap_dir, dt_handle;
    char text[16];
    unsigned int set_mode, gfx_kind;
    unsigned int press_context, last_context, p2_context;
    /* Async second-tap capture. Appended to preserve existing runtime offsets
     * consumed by diagnostic readers. Named compiler offsets are emitted as
     * unloaded owner metadata, so they do not occupy camera RAM. pending is
     * the generation token; queued UI work must still match it before acting. */
    unsigned int dt_candidate_window;
    volatile unsigned int dt_retry_generation, dt_retry_pending;
    volatile unsigned int dt_retry_posted_generation, dt_retry_posted;
    volatile unsigned int dt_retry_ticks;
    volatile unsigned int dt_retry_timer_owner;
};

/* Snap log record (patch state +0x280 + 16 * (seq & 7)). */
struct snap_record {
    unsigned char seq;
    unsigned char kind;         /* SNAP_KIND_* */
    unsigned char c_rec;        /* C_REC state */
    unsigned char direction;    /* direction flag before the move */
    int start;                  /* position */
    int delta;                  /* move in pulses (+ toward near) */
    union {
        unsigned int unsettled; /* 0x7fffffff until the overlay clear */
        struct {
            short position;     /* raw position at the overlay clear */
            unsigned char direction;
            unsigned char moving;
        } settled;
    };
};
#define SNAP_UNSETTLED INT_MAX     /* record.unsettled until the overlay clear */
#define SNAP_KIND_SINGLE 0
#define SNAP_KIND_OVERSHOOT 1
#define SNAP_KIND_RETURN 2
#define SNAP_KIND_AT_TARGET 3
#define SNAP_KIND_RETURN_SKIPPED 4

/* Counters and last values (patch state +0x200..+0x2ff); racy, diagnostic. */
struct snap_log {
    unsigned int presses;           /* +0x00 */
    unsigned int armed;
    unsigned int forwarded_presses;
    unsigned int holds;
    unsigned int stale_reposts;     /* +0x10 */
    unsigned int timer_failures;
    unsigned int releases;
    unsigned int short_presses;
    unsigned int late_releases;     /* +0x20 */
    unsigned int forwarded_releases;
    unsigned int snaps;
    unsigned int at_target;
    unsigned int refused;           /* +0x30 */
    unsigned int timer_fires;
    unsigned int reposts;
    int last_post_result;
    unsigned int last_event;        /* +0x40 */
    unsigned int last_argument;
    unsigned int last_c_rec_state;
    int last_position;
    int last_delta;                 /* +0x50 */
    unsigned int last_cpu;
    unsigned int last_refusal;      /* SNAP_REFUSED_* */
    unsigned int last_forward_reason; /* SNAP_FORWARD_* */
    unsigned int overlays;          /* +0x60 */
    unsigned int ring_count;
    unsigned int sets;
    unsigned int double_tap_windows;
    unsigned int draws;             /* +0x70 shooting display renders (overlay render task) */
    unsigned int spare[3];
    struct snap_record ring[8];     /* +0x80 */
};
#define SNAP_REFUSED_MODE 1
#define SNAP_REFUSED_POSITION 2
#define SNAP_REFUSED_PERMISSION 3
#define SNAP_FORWARD_CONTEXT 1      /* disabled, other C_REC state or event */
#define SNAP_FORWARD_NOT_MF 2
#define SNAP_FORWARD_KEY_ASSIGNED 4
#define SNAP_FORWARD_NO_TIMER 5
#define SNAP_FORWARD_HOLD 6         /* hold reached: stock instant AF */

/* Shared JSON settings (settings.c, lib/settings):
 * FUJIMOD/SETTINGS.JSN, section snap_focus. */
extern struct x70_settings_file snap_settings;

/* Options; defaults = DEFAULTS of tools/x70_snap_focus_patch.py. */
extern unsigned int snap_enabled;
extern unsigned int snap_graphics;      /* 0: debug text line instead of the mark */
extern unsigned int snap_use_distance_table;
extern char snap_distance_label[];
extern struct snap_runtime snap_runtime;
extern struct snap_log snap_log;
/* Development refusal stage, shown as Fnn by a diagnostic build. */
extern unsigned int snap_refusal_stage;

/* snap_focus.c */
int snap_request_hyperfocal(void);
void snap_recompose(void);
void snap_trigger_tap(void);
void snap_trigger_phase(enum x70_trigger_phase, unsigned int);
int snap_trigger_double_tap_available(void);

#endif
