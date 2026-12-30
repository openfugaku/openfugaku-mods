#ifndef FM_FRAME_PREVIEW_XP5_CACHEABLE_ALIAS_H
#define FM_FRAME_PREVIEW_XP5_CACHEABLE_ALIAS_H

#include <stdint.h>

#include "../include/fm_frame_preview.h"
#include "completed_frame_preview_xp5_target.generated.h"

/* The optional part: where a body names movie_preview_cacheable_alias (the
 * GFX100RF, whose 1600 x 900 source is three times the X-E5's), the workers
 * read the live buffer through a cacheable alias of the low 1 GiB instead of
 * the stock non-cacheable mapping. Without the field these are no-ops and
 * every band is read through the stock mapping. */
#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_CACHEABLE_ALIAS
/* After the lease is taken, on the UI task: map the alias if the stock table
 * allows it (FM_FramePreview_alias says why not). */
void FM_FramePreviewXp5_aliasMap(void);
/* Once no worker runs any more. */
void FM_FramePreviewXp5_aliasUnmap(void);
/* Render a band through the alias, each source line invalidated before it is
 * read; 0 if this core cannot use the alias (the caller renders it). */
int FM_FramePreviewXp5_aliasRender(FM_FramePreviewRender render, const uint8_t *source,
                                   uint8_t *destination, unsigned width, unsigned rows,
                                   unsigned pitch);
#else
static inline void FM_FramePreviewXp5_aliasMap(void) {}
static inline void FM_FramePreviewXp5_aliasUnmap(void) {}
static inline int FM_FramePreviewXp5_aliasRender(FM_FramePreviewRender render,
                                                 const uint8_t *source, uint8_t *destination,
                                                 unsigned width, unsigned rows, unsigned pitch)
{
    (void)render, (void)source, (void)destination, (void)width, (void)rows, (void)pitch;
    return 0;
}
#endif

#endif
