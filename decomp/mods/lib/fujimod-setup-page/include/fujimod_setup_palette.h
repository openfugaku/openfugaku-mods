/* FUJIMOD SET-UP's appearance as colors (the web prototype's palette.ts):
 * the swatches REC, SET-UP and PLAY COLOR choose from, and BACKGROUND
 * COLOR's hue, which tints every gray at that gray's own value so bevels
 * and focus keep their contrast. Plain functions over 8-bit RGB, for the
 * page and for the theme that applies them. */
#ifndef FUJIMOD_SETUP_PALETTE_H
#define FUJIMOD_SETUP_PALETTE_H

#include "fujimod_setup_appearance.h"

struct FM_Rgb {
    unsigned char r, g, b;
};

static const struct FM_Rgb FM_SETUP_SWATCHES[FUJIMOD_SETUP_APPEARANCE_SWATCHES] = {
    {185, 16, 0},   {232, 92, 0},   {214, 160, 0},  {0, 140, 50},
    {0, 150, 136},  {0, 104, 216},  {88, 86, 214},  {150, 60, 200},
    {214, 40, 110}, {120, 120, 126}, {160, 120, 80}, {230, 230, 230},
};

/* The tint's saturation for the hues and the muted hues, and one hue step in
 * degrees. */
#define FM_SETUP_TINT_SATURATION 0.6f
#define FM_SETUP_MUTED_SATURATION 0.25f
#define FM_SETUP_HUE_STEP (360.0f / (float)FUJIMOD_SETUP_APPEARANCE_HUES)

static inline struct FM_Rgb FM_Setup_hsv(float hue, float saturation, float value)
{
    float channel[3];
    static const float n[3] = {5.0f, 3.0f, 1.0f};
    for (unsigned int i = 0; i < 3u; ++i) {
        float k = n[i] + hue / 60.0f;
        while (k >= 6.0f) k -= 6.0f;
        float m = k < 4.0f - k ? k : 4.0f - k;
        if (m > 1.0f) m = 1.0f;
        if (m < 0.0f) m = 0.0f;
        channel[i] = (value - value * saturation * m) * 255.0f + 0.5f;
    }
    return (struct FM_Rgb){(unsigned char)channel[0], (unsigned char)channel[1],
                           (unsigned char)channel[2]};
}

/* A swatch by index; out-of-range indices are the first. */
static inline struct FM_Rgb FM_Setup_swatch(int index)
{
    return FM_SETUP_SWATCHES[(unsigned int)index < FUJIMOD_SETUP_APPEARANCE_SWATCHES ?
                             (unsigned int)index : 0u];
}

/* Whether BACKGROUND COLOR `value` is a muted hue, and its hue in degrees. */
static inline int FM_Setup_muted(int value)
{
    return value >= FUJIMOD_SETUP_APPEARANCE_HUES;
}

static inline float FM_Setup_hue(int value)
{
    return (float)(value % FUJIMOD_SETUP_APPEARANCE_HUES) * FM_SETUP_HUE_STEP;
}

/* BACKGROUND COLOR `value` drawn bright enough to read: a hue, a muted hue,
 * the matching gray, or black. */
static inline struct FM_Rgb FM_Setup_hueColor(int value)
{
    if (value == FUJIMOD_SETUP_APPEARANCE_BLACK) return (struct FM_Rgb){0, 0, 0};
    if (value < 0) return FM_Setup_hsv(0.0f, 0.0f, 0.62f);
    return FM_Setup_hsv(FM_Setup_hue(value), FM_Setup_muted(value) ? 0.3f : 0.7f, 0.62f);
}

/* The gray of 8-bit `level` under BACKGROUND COLOR `value`: tinted with its
 * hue at that level, or unchanged for GRAY and BLACK (the theme makes BLACK's
 * page black). */
static inline struct FM_Rgb FM_Setup_tint(int value, unsigned char level)
{
    if (value < 0) return (struct FM_Rgb){level, level, level};
    return FM_Setup_hsv(FM_Setup_hue(value), FM_Setup_muted(value) ?
                        FM_SETUP_MUTED_SATURATION : FM_SETUP_TINT_SATURATION,
                        (float)level / 255.0f);
}

#endif
