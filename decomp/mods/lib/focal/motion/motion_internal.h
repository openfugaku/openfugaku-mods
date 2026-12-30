#ifndef FOCAL_MOTION_INTERNAL_H
#define FOCAL_MOTION_INTERNAL_H

#include "focal_curve.h"

/* What a curve's step function returns. */
enum {
    FOCAL__CURVE_MOVING,
    FOCAL__CURVE_AT_REST, /* the step put it at rest */
    FOCAL__CURVE_PASSES,  /* a spring within its rest test, left where the step put it */
};

/* Focal_Curve_step without the snap of a spring that passes its rest test:
 * a member of an animation group keeps integrating until its group rests. */
int Focal__Curve_run(const struct Focal_Curve *curve, struct Focal_CurveState *state,
                     float target, float dt_ms, float *used_ms);

#endif
