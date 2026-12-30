#ifndef TONE_STEPS_H
#define TONE_STEPS_H
/* H/S values use signed half units; COLOR uses whole units. */
int tone_steps_current(unsigned int axis, int fallback_value);
unsigned int tone_steps_key(unsigned int axis, int value);
void tone_steps_preview(unsigned int axis, int value);
void tone_steps_export(void *dev, unsigned short *out);
int tone_steps_half(const void *dev, unsigned int axis);
int tone_steps_stale(unsigned int axis);
#endif
