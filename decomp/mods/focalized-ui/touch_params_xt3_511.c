/* The X-T3 touch panel's recognizer parameters. */
#include "touch_params.h"

/* The X-T3's rear LCD is, like the X-T20's, a 3.0-inch 1.04M-dot panel, and the stock touch task
 * decodes its reports the same way (12-bit coordinates, one record of two contact slots), so the
 * distances and times are the X-T20's (touch_params_xt20_211.c). The camera's panel report interval
 * and screen-pixel scale are unchecked. */
#define POINTS(pt) ((pt) * (288.0f / 163.0f))
const struct Focal_GestureParams Focalized_touchParams = {
    .clock_per_ms = 3000.0f,
    .pan_threshold = POINTS(10.0f),
    .tap_movement = POINTS(51.75f),
    .tap_max_ms = 1491.7f,
    .long_press_ms = 508.3f,
    .long_press_slop = POINTS(10.25f),
    .content_touch_delay_ms = 151.3f,
    .velocity_previous_weight = 0.8f,
    .velocity_limit = 20000.0f,
    .release_still_ms = 100.0f,
    .prediction_ms = 20.0f,
    .edge_width = POINTS(3.75f),
    .edge_threshold = POINTS(15.25f),
    .edge_corridor = POINTS(45.1f),
    .edge_corridor_floor = POINTS(20.0f),
    .edge_corridor_ms = 500.0f,
    .swipe_fraction = 0.532f,
    .swipe_velocity = POINTS(321.0f),
};
