#ifndef FM_GL_STRAIGHT_ALPHA_H
#define FM_GL_STRAIGHT_ALPHA_H

#include "alpha_reciprocals.generated.h"

static inline __attribute__((always_inline)) unsigned int FM_GL_straightComponent(unsigned int color, unsigned int factor)
{
    color = (color * factor + 32768u) >> 16;
    return color > 255u ? 255u : color;
}

/* Display group 1 format 11 consumes straight A,B,G,R bytes. GLES
 * source-over on transparent storage produces premultiplied RGB instead. */
static inline __attribute__((always_inline)) unsigned int FM_GL_straightAlpha(unsigned int pixel)
{
    unsigned int alpha = pixel & 255u, factor, rgb = pixel >> 8;
    if (alpha == 255u) return pixel;
    if (!alpha) return 0;
    factor = FM_GL_alphaReciprocals[alpha];
    if (((rgb ^ (rgb >> 8)) & 65535u) == 0) {
        unsigned int gray = FM_GL_straightComponent(rgb & 255u, factor);
        return alpha | (gray * 0x01010100u);
    }
    return alpha |
        (FM_GL_straightComponent((pixel >> 8) & 255u, factor) << 8) |
        (FM_GL_straightComponent((pixel >> 16) & 255u, factor) << 16) |
        (FM_GL_straightComponent(pixel >> 24, factor) << 24);
}
#endif
