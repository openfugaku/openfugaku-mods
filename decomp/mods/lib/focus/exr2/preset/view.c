/* X70 shooting-symbol visibility and fixed-lens scale calibration. */
#include "snap_stock.h"
#include "../../include/fm_focus_preset.h"
#include "../../include/fm_focus_preset_view.h"
#include "stock_state.h"
#include "x70_osd_image.h"

X70_SHARED int snap_badge_x = 84;           /* badge box, left aligned with the MF badge */
X70_SHARED int snap_badge_y = 372;
X70_SHARED int snap_badge_h = 26;
X70_SHARED int snap_triangle_y = 430;       /* triangle top, under the distance bar */

int FM_FocusPreset_overlayVisible(void)
{
    unsigned int state, display;

    if (SNAP_UI_MODE() != 3)
        return 0;
    state = SNAP_REC_STATE();
    if (state != 4 && state != 5)
        return 0;
    if (SNAP_FOCUS_MODE() != 0)
        return 0;
    display = SNAP_DISPLAY_MODE();
    if (display != 0 && display != 8)
        return 0;
    /* Match the stock shooting-symbol gates (overlay descriptor policy). */
    return query_descriptor_style_enabled() != 0 && overlay_input_low_flags_are_clear() == 1;
}

/* The distance-table entry nearest target (first of equals). */
const struct snap_distance_label *snap_nearest_label(int target)
{
    const struct snap_distance_label *best = &snap_distance_table[0];
    unsigned int i, count = snap_distance_count;
    int distance, closest = INT_MAX;

    for (i = 0; i < count; i++) {
        distance = snap_distance_table[i].pulses - target;
        if (distance < 0)
            distance = -distance;
        if (distance < closest) {
            closest = distance;
            best = &snap_distance_table[i];
        }
    }
    return best;
}

/* Triangle center x on the MF scale, interpolated between table rows. */
int snap_triangle_x(int target)
{
    unsigned int i, count = snap_distance_count;
    int p0, p1, x0, x1;

    if (count > snap_triangle_x_count)
        count = snap_triangle_x_count;
    if (count == 0)
        return 0;
    if (target <= snap_distance_table[0].pulses)
        return snap_triangle_x_table[0];
    for (i = 1; i < count; i++) {
        p1 = snap_distance_table[i].pulses;
        if (target <= p1) {
            p0 = snap_distance_table[i - 1].pulses;
            x0 = snap_triangle_x_table[i - 1];
            x1 = snap_triangle_x_table[i];
            return x0 + (x1 - x0) * (target - p0) / (p1 - p0);
        }
    }
    return snap_triangle_x_table[count - 1];
}

static void draw_native(void *context, int x, int y, const void *pixels,
    unsigned int width, unsigned int height, unsigned int stride)
{
    (void)context;
    x70_osd_image(x, y, pixels, width, height, stride);
}

int FM_FocusPreset_graphicsView(struct FM_FocusPresetView *view, int target, int marker, int hyperfocal)
{
    (void)hyperfocal;
    if (!view) return 0;
    view->image = draw_native;
    view->context = 0;
    view->rotation = 0;
    view->badge_x = READ(snap_badge_x);
    view->badge_y = READ(snap_badge_y);
    view->triangle_x = marker ? snap_triangle_x(target) : 0;
    view->triangle_y = READ(snap_triangle_y);
    return 1;
}
