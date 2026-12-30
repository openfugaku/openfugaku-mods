/* tone-steps on the X-Processor 4: the state shared by the menu side (tone_steps.c) and each body's engine. */
#ifndef TONE_STEPS_XP4_H
#define TONE_STEPS_XP4_H

/* The properties of HIGHLIGHT TONE and SHADOW TONE (the X-T3's unless the target names its own). */
#ifdef XP4_TONE_HIGHLIGHT_PROPERTY
#define TONE_STEPS_XP4_HIGHLIGHT ((unsigned int)XP4_TONE_HIGHLIGHT_PROPERTY)
#define TONE_STEPS_XP4_SHADOW ((unsigned int)XP4_TONE_SHADOW_PROPERTY)
#else
#define TONE_STEPS_XP4_HIGHLIGHT 0x31eu
#define TONE_STEPS_XP4_SHADOW 0x320u
#endif

struct tone_steps_xp4 {
    unsigned int enabled[2], value[2];
    unsigned int calls, blends, stale;
    int last_family, last_shadow, last_highlight, last_cls;
    int status[2];
};
extern volatile struct tone_steps_xp4 tone_steps_xt3;

/* The state word (../xpp/tone_steps_xpp.h) of an axis (0 HIGHLIGHT, 1 SHADOW): 0 unless a half step is current. */
int tone_steps_xp4_word(unsigned int axis);
/* The HIGHLIGHT/SHADOW key of a value in half units: the stock key of a whole step, else the extra key. */
unsigned int tone_steps_xp4_key(int half);
/* C1-C7 (xt3-511/custom.c): the extra key an axis's slot keeps (0 for none) and its recall. */
int tone_steps_xp4_extra_get(unsigned int axis);
void tone_steps_xp4_extra_set(unsigned int axis, int value);
#endif
