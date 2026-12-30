/* Native MF-scale layout; evidence and painter selection: graphics-path.md. */
#include "../../include/fm_focus_preset_view.h"
#include "../../include/fm_focus_preset.h"
#include "readback_hooks.h"
#include "fm_focus_scale.h"
#include "hyperfocal.h"
#include "output.h"
#include "xpp_osd_image.h"
#include "x70mod.h"

/* The view orientation halfword of the lens execution snapshot: X-T20 +0x8e88; a target header names its own. */
#ifndef XPP_OSD_SNAPSHOT_ORIENTATION
#define XPP_OSD_SNAPSHOT_ORIENTATION 0x8e88
#endif
/* What the badge stands above on the LCD: the MF badge. A target header names its own where stock draws its
 * command dial label there. */
#ifndef XPP_OSD_LCD_SNAP_BADGE_FLOOR
#define XPP_OSD_LCD_SNAP_BADGE_FLOOR 397
#endif
extern volatile unsigned char osd_output_format;
extern volatile unsigned char * volatile osd_lens_execution_snapshot;

#ifndef READ
#define READ(value) (*(volatile __typeof__(value) *)&(value))
#endif
X70_SHARED int snap_badge_x = 84;           /* badge box, left aligned with the MF badge */
X70_SHARED int snap_badge_y = 372;
X70_SHARED int snap_badge_h = 26;
X70_SHARED int snap_triangle_y = 430;       /* triangle top, under the distance bar */

int FM_FocusXpp_readOutput(struct FM_FocusXppOutput *input)
{
    struct FM_FocusXppOutput candidate;
    candidate.output = osd_output_format;
    candidate.snapshot = osd_lens_execution_snapshot;
    if (candidate.output > 1 || !candidate.snapshot) return 0;
    candidate.orientation = *(const volatile unsigned short *)(candidate.snapshot + XPP_OSD_SNAPSHOT_ORIENTATION);
    candidate.rotation = candidate.output == 0 ? 0 :
        candidate.orientation == 0x2001 ? 90 : candidate.orientation == 0x2003 ? 270 : 0;
    if (candidate.output != osd_output_format ||
        candidate.snapshot != osd_lens_execution_snapshot) return 0;
    *input = candidate;
    return 1;
}

static int read_view(struct FM_FocusXppOutput *input)
{
    return FM_FocusPreset_overlayVisible() && FM_FocusXpp_readOutput(input);
}

static void paint_canvas(void *context, int x, int y, const void *pixels,
    unsigned int width, unsigned int height, unsigned int stride)
{
    const struct FM_FocusPresetView *view = context;
    xpp_osd_canvas_image_in_group(1, x, y, pixels, width, height, stride, width, height,
        (enum xpp_osd_view_rotation)view->rotation);
}

static int compatible(const struct FM_FocusXppFrameSample *a,
                      const struct FM_FocusXppFrameSample *b)
{
    return a->context == b->context && a->frame.iris == b->frame.iris &&
        a->frame.context == b->frame.context;
}

static int hyperfocal_selected(void)
{
    return __atomic_load_n(&snap_hyperfocal, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&snap_hyperfocal_once, __ATOMIC_ACQUIRE);
}

static int hyperfocal_selection_matches(int marker, int hyperfocal)
{
    return !marker || hyperfocal_selected() == !!hyperfocal;
}

/* Integer center of the stock marker. Its helper uses -2 at the near clamp,
 * including the EVF's odd-width marker. Never borrow its global index field. */
static int marker_center(unsigned int index, unsigned int span, unsigned int width)
{
    int left = (int)(index * span / 100) - (int)(width / 2);
    if (left + (int)width > (int)span) left = (int)(span + 2 - width);
    else if (left < 0) left = -2;
    return left + (int)(width / 2);
}

int FM_FocusPreset_graphicsView(struct FM_FocusPresetView *view, int target, int marker, int hyperfocal)
{
    struct FM_FocusPresetView candidate;
    struct FM_FocusXppFrameSample before, after;
    struct FM_FocusXppHyperfocalSample hyper;
    struct FM_FocusXppOutput input, confirmed;
    unsigned int index, span, marker_width;
    int mf_x, badge_floor, marker_y, marker_height;
    int badge_x = READ(snap_badge_x), badge_y = READ(snap_badge_y);
    int badge_h = READ(snap_badge_h), triangle_y = READ(snap_triangle_y);
    if (!view || badge_x < -32000 || badge_x > 32000 ||
        badge_y < -32000 || badge_y > 32000 || triangle_y < -32000 || triangle_y > 32000 ||
        badge_h <= 0 || badge_h > 480 || !hyperfocal_selection_matches(marker, hyperfocal)) return 0;
    if (!read_view(&input) || !hyperfocal_selection_matches(marker, hyperfocal)) return 0;
    if (marker && hyperfocal) {
        /* The shared caption target was captured earlier; bind this view to
         * the same live hyperfocal result before laying out its marker. */
        if (!hyperfocal_selection_matches(marker, hyperfocal) ||
            !FM_FocusXpp_hyperfocalSnapshot(&hyper) ||
            !hyperfocal_selection_matches(marker, hyperfocal) ||
            hyper.target != (unsigned int)target) return 0;
    }
    if (input.output == 0) {
        mf_x = 82; badge_floor = XPP_OSD_LCD_SNAP_BADGE_FLOOR;
        marker_y = 418; marker_height = 8; span = 400; marker_width = 4;
    } else if (!input.rotation) {
        mf_x = 112; badge_floor = 423;
        marker_y = 440; marker_height = 6; span = 300; marker_width = 3;
    } else {
        mf_x = 90; badge_floor = 544;
        marker_y = 562; marker_height = 6; span = 300; marker_width = 3;
    }
    candidate.rotation = input.rotation;
    candidate.image = paint_canvas;
    candidate.context = view;
    /* Keep the debug placement knobs as offsets from the shared defaults.
     * In portrait, place the badge before the scale to leave its marker clear. */
    candidate.badge_x = mf_x + badge_x - 84;
    candidate.badge_y = badge_floor - badge_h - 4 + badge_y - 372;
    candidate.triangle_y = marker_y + marker_height + 4 + triangle_y - 430;
    candidate.triangle_x = 0;
    if (marker) {
        int before_ready, indexed, after_ready;
        if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
        before_ready = FM_FocusXpp_frameSnapshot(&before);
        if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
        if (hyperfocal && (!before_ready || !compatible(&hyper.frame, &before))) return 0;
        if (before_ready) {
            if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
            indexed = FM_FocusScale_scalarScaleIndex((unsigned int)target, &index);
            if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
            if (indexed) {
                if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
                after_ready = FM_FocusXpp_frameSnapshot(&after);
                if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
                if (hyperfocal && (!after_ready || !compatible(&hyper.frame, &after))) return 0;
                if (after_ready && compatible(&before, &after)) {
                    int origin = input.output == 0 ? 160 : input.rotation ? 90 : 170;
                    candidate.triangle_x = origin + marker_center(index, span, marker_width);
                }
            }
        }
    }
    if (!hyperfocal_selection_matches(marker, hyperfocal) || !read_view(&confirmed) ||
        input.output != confirmed.output || input.orientation != confirmed.orientation ||
        input.snapshot != confirmed.snapshot || !hyperfocal_selection_matches(marker, hyperfocal))
        return 0;
    if (marker && hyperfocal &&
        (!hyperfocal_selection_matches(marker, hyperfocal) ||
         !FM_FocusXpp_hyperfocalMatches(&hyper) ||
         !hyperfocal_selection_matches(marker, hyperfocal))) return 0;
    /* The final view check calls native visibility code. For hyperfocal
     * captions, any stale calibration invalidates the whole view; saved-mm
     * captions keep the previous behavior of suppressing only the marker. */
    if (marker && hyperfocal) {
        if (!hyperfocal_selection_matches(marker, hyperfocal) ||
            !FM_FocusXpp_frameSnapshot(&after) ||
            !hyperfocal_selection_matches(marker, hyperfocal) ||
            !compatible(&hyper.frame, &after) ||
            (candidate.triangle_x && !compatible(&before, &after))) return 0;
    } else if (candidate.triangle_x) {
        if (!hyperfocal_selection_matches(marker, hyperfocal) ||
            !FM_FocusXpp_frameSnapshot(&after) ||
            !hyperfocal_selection_matches(marker, hyperfocal)) {
            candidate.triangle_x = 0;
        } else if (!compatible(&before, &after)) {
            candidate.triangle_x = 0;
        }
    }
    if (!hyperfocal_selection_matches(marker, hyperfocal)) return 0;
    *view = candidate;
    return 1;
}
