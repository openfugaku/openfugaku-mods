/* A noise floor provider and the rows that show its levels in stock's own
 * lists (lib/menu-stock-choices/noise and noise-xt3). */
#ifndef FM_NOISE_FLOOR_PORT_H
#define FM_NOISE_FLOOR_PORT_H

/* Menu keys of the added levels, past stock's own and its aggregate query. */
enum {
    FM_NOISE_EXR2_LUMA_OFF = 6, FM_NOISE_EXR2_COLOR_LOW, FM_NOISE_EXR2_SPECKLE, FM_NOISE_EXR2_OFF,
    FM_NOISE_XPP_MINUS_5 = 10, FM_NOISE_XPP_MINUS_6,
    FM_NOISE_XP4_LUMA_OFF = 10, FM_NOISE_XP4_COLOR_LOW,
};

/* 1 while the added levels are withdrawn. */
int FM_NoiseFloor_hidden(void);
/* The rows follow that (EXR II). */
void FM_NoiseFloor_showRows(void);
/* X-Processor 4's rows own the choice, because only they know the body's
 * setting: offer or withdraw it, and the key in effect. */
void FM_NoiseRows_offer(int offered);
unsigned int FM_NoiseRows_current(void);
/* The key last chosen, for the walkthroughs' picker record. */
extern volatile unsigned int noise_reduction_value;

#endif
