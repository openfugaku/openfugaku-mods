#ifndef FM_BAKED_PAGES_H
#define FM_BAKED_PAGES_H

/* A glyph cache whose pages were filled on the host (bake.py --pages) and
 * stay where the build put them: the renderer draws glyph quads from
 * read-only pixels, and the cache costs its bookkeeping only (struct
 * x70_glyphs without pages: 8,480 bytes).
 *
 * For builds whose cache keeps its pixels outside the struct
 * (X70_GLYPHS_EXTERNAL_PAGES in every unit that sees struct x70_glyphs).
 * Nothing may write such a cache: the build links no glyph rasterizer, so
 * x70_glyphs_ensure fails for a glyph nobody baked and the text draws
 * without it, and nothing calls x70_glyphs_insert. */

#include "x70_glyphs.h"

#ifdef X70_GLYPHS_EXTERNAL_PAGES
/* Make `cache` hold `count` baked glyphs over `pages` (`pages_bytes` bytes,
 * rows of X70_GLYPHS_PAGE pixels), with `tracking` as x70_glyphs_init's.
 * 0, or -1 with the cache empty when the glyphs are not sorted by size and
 * code, are more than the cache holds, or name pixels outside `pages`.
 * `pages` must outlive the cache. */
int FM_BakedPages_attach(struct x70_glyphs *cache, const struct x70_glyph *glyphs,
                         unsigned int count, const unsigned char *pages,
                         unsigned int pages_bytes, int tracking);
#endif

#endif
