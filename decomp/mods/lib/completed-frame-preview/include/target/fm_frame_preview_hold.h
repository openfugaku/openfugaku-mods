#ifndef FM_FRAME_PREVIEW_HOLD_H
#define FM_FRAME_PREVIEW_HOLD_H

/* What an implementation holds while its lease is out, so the loader drains
 * the preview before it retreats. The body wiring picks the variant:
 * xp5/lifetime-hold registers `stop` with lib/lifetime (X-E5); xp5/no-lifetime-hold
 * grants a hold that holds nothing, for a body whose loader stops the preview
 * through FM_FramePreview_stop_requested only (GFX100RF). */

/* `stop` answers 1 while it is still draining and 0 once the lease is free;
 * after 0 the hold is gone. Returns 0 if no hold could be taken. */
int FM_FramePreviewXp5_holdTake(int (*stop)(void));
/* Give back a hold that is still held. */
void FM_FramePreviewXp5_holdRelease(void);

#endif
