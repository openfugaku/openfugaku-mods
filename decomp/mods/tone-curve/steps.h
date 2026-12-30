#ifndef TONE_CURVE_STEPS_H
#define TONE_CURVE_STEPS_H
/* Optional half-step provider (the tone-steps mod). Each is null when that mod
 * is not built, and TONE CURVE then offers whole steps. Values are signed
 * half units; axis 0 is HIGHLIGHT, 1 is SHADOW. */
int tone_steps_current(unsigned int axis, int fallback_value) __attribute__((weak));
unsigned int tone_steps_key(unsigned int axis, int value) __attribute__((weak));
void tone_steps_preview(unsigned int axis, int value) __attribute__((weak));
#endif
