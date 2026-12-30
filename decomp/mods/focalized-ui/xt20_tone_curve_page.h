#ifndef FOCALIZED_XT20_TONE_CURVE_PAGE_H
#define FOCALIZED_XT20_TONE_CURVE_PAGE_H

#include "focal_control.h"

extern const struct Focal_ControlProps Focalized_xt20ToneCurveControl;
extern void (*const Focalized_xt20ToneCurveDrawPage)(void) __attribute__((weak));

void Focalized_xt20ToneCurveApply(void);
void Focalized_xt20ToneCurveBack(void);

#endif
