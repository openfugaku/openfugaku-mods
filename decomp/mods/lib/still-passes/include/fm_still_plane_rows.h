#ifndef FM_STILL_PLANE_ROWS_H
#define FM_STILL_PLANE_ROWS_H

#include "fm_caches.h"

/* CPU0's cache maintenance of the stock still plane, by line: `rows` whole
 * rows from the plane row that starts at `row`, each with its padding, the
 * last one too. The one range for both places a whole-cache walk used to
 * cover: the pass runner after the image engine's DMA, before a pass reads
 * the plane, and each two-core stage before it offers core 1 its rows. A
 * rectangle passes the starts of its rows, not its first pixel: from there,
 * rows * pitch would run past the plane's end. The emulator's data-cache
 * check does not cover this plane; lib/still-fused/tests/plane_rows_check.c does. */
static inline void FM_StillPlaneRows_transfer(const void *row, unsigned int rows, unsigned int pitch,
                                              enum FM_CachesKind kind)
{
    (void)FM_Caches_transferEnclosing(row, rows * pitch, kind, FM_CACHES_NONE);
}

#endif
