/* One render pass's body-specific layout and image destination, for the part
 * that draws the mark (fm_focus_preset_mark.h). */
#ifndef FM_FOCUS_PRESET_VIEW_H
#define FM_FOCUS_PRESET_VIEW_H

/* Where the mark goes, for tuning; 720x480 LCD pixels. The body's view
 * defines them. */
extern int snap_badge_x, snap_badge_y, snap_badge_h, snap_triangle_y;

struct FM_FocusPresetView {
    /* Draws an image the way this pass needs it, given context. */
    void (*image)(void *context, int x, int y, const void *pixels,
                  unsigned int width, unsigned int height, unsigned int stride);
    void *context;
    unsigned int rotation;
    int badge_x, badge_y, triangle_x, triangle_y;
};

/* The caller owns view until drawing finishes. marker requests a scale
 * coordinate for target; an unavailable coordinate remains zero. hyperfocal
 * identifies the captured caption kind, so the body can validate its optics. */
int FM_FocusPreset_graphicsView(struct FM_FocusPresetView *view, int target, int marker, int hyperfocal);
#endif
