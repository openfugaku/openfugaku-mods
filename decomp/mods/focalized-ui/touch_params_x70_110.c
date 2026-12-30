/* The X70 touch panel's recognizer parameters. */
#include "touch_params.h"

/* One iOS point is 288/163 panel pixels. Values cite iOS 18.6 measurements
 * in tests/ios_scroll_reference/: "touch" names a value (its bracket's
 * midpoint) of touch/touch-measurements.generated.json, the others
 * CONSTANTS.md sections. Those marked tuned are this camera's own; the
 * corpus has no number for them. */
#define POINTS(pt) ((pt) * (288.0f / 163.0f))
const struct Focal_GestureParams Focalized_touchParams = {
    .clock_per_ms = 3000.0f,            /* the checked timer clock */
    /* touch scroll.pan_threshold, table.pan_threshold: 10 pt; "Recognition
     * and arbitration": 9.5 pt, also (9.5, 9.5), remains a tap. */
    .pan_threshold = POINTS(10.0f),
    .tap_movement = POINTS(51.75f),     /* touch tap.max_movement */
    .tap_max_ms = 1491.7f,              /* touch tap.max_duration */
    .long_press_ms = 508.3f,            /* touch long_press.min_duration */
    .long_press_slop = POINTS(10.25f),  /* touch long_press.allowable_movement */
    /* touch scroll.content_touches_delay, table.highlight_delay. */
    .content_touch_delay_ms = 151.3f,
    /* "Input velocity": 0.8 u[n-1] + 0.2 u[n]. */
    .velocity_previous_weight = 0.8f,
    .velocity_limit = 20000.0f,         /* tuned */
    /* Tuned: the panel's lift can arrive 76 ms after the last move report
     * of a finger that stopped 40 ms before lifting (emulator,
     * focalized-ui/tab_navigation/swipe_roots). The 400 ms hold of touch
     * paging.release_fraction releases at rest. */
    .release_still_ms = 100.0f,
    /* Tuned: one moving report interval (20 ms). */
    .prediction_ms = 20.0f,
    .edge_width = POINTS(3.75f),        /* touch navigation.edge_width */
    .edge_threshold = POINTS(15.25f),   /* touch navigation.edge_threshold */
    /* "Recognition and arbitration": vertical wins beyond
     * max(20 pt, 45.1 pt * (1 - t / 0.5 s)). */
    .edge_corridor = POINTS(45.1f),
    .edge_corridor_floor = POINTS(20.0f),
    .edge_corridor_ms = 500.0f,
    .swipe_fraction = 0.532f,           /* touch paging.release_fraction */
    .swipe_velocity = POINTS(321.0f),   /* touch paging.flick_velocity */
};
