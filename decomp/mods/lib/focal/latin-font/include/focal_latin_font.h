#ifndef FOCAL_LATIN_FONT_H
#define FOCAL_LATIN_FONT_H

/* The baked pages (font.json; lib/glyphs-baked bake.py --pages), in the
 * form Focal_RuntimePicturesConfig takes them. */
#include "x70_glyphs.h"

extern const struct x70_glyph focal_latin_font_glyphs[];
extern const unsigned int focal_latin_font_glyph_count;
extern const unsigned char focal_latin_font_pages[];
extern const unsigned int focal_latin_font_pages_bytes;

#endif
