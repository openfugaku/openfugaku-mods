#ifndef FM_GLYPH_COVERAGE_H
#define FM_GLYPH_COVERAGE_H
#include "x70_glyphs.h"

int FM_GlyphCoverage_hasHebrewAdvance(unsigned int code);
int FM_GlyphCoverage_copyAlpha(
    const unsigned char *source, unsigned char *destination,
    unsigned int width, unsigned int height, unsigned int stride);
int FM_GlyphCoverage_inkBounds(const unsigned char *source, unsigned int width,
                           unsigned int height, unsigned int stride,
                           unsigned int *left, unsigned int *top,
                           unsigned int *ink_width, unsigned int *ink_height);
int FM_GlyphCoverage_isPictogram(unsigned int code);
int FM_GlyphCoverage_stretchToLCD(struct x70_glyph_bitmap *cell);
#endif
