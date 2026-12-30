/* Still-image workers do not save vector registers. */
#if defined(__arm__) && defined(__ARM_ARCH_7A__) && !defined(__clang__)
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing", "no-tree-loop-distribute-patterns")
#endif
#include "fm_film_border.h"

#define FM_SMOOTH_CAP 26u
#define FM_SMOOTH_PAD 3u

unsigned int FM_Border_glyph(unsigned int c);
unsigned int FM_Border_smooth_width(const FM_BorderFont *font, const char *s, unsigned int cap);
void FM_Border_smooth_text(const struct FM_Border_raster *r, int x, int cap_top, const char *s,
                           unsigned int cap, int x_end, unsigned int ink, unsigned int alpha);
