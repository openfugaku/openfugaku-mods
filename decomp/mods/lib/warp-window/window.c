#include "fm_warp_window.h"

/* Twice the crop center's offset from the stock source center, in source
 * pixels. The warp centers the stock destination on source_max/2, even when
 * digital teleconversion samples only a smaller window of the source buffer;
 * scaling an absolute destination coordinate would lose that origin. */
static int center_offset(const struct FM_warp_axis *axis)
{
    int displacement = ((int)(2 * axis->start + axis->length) - (int)axis->destination) * (int)axis->scale;
    return displacement / 4096 * (int)(1u << axis->shift);
}

static unsigned int step(const struct FM_warp_axis *axis)
{
    return axis->alignment > (1u << axis->shift) ? axis->alignment : 1u << axis->shift;
}

/* Both edges stay inside the source only when limit >= (D-1) * scale/4096.
 * The crop used to compute its extent in decimated units and floor it:
 * - M 65:24 (D 1280, scale 5803, shift 0) needed 1812.02 against limit 1812;
 *   that JPEG froze the camera with HIGH PERFORMANCE on.
 * - The RAF's 1920-wide preview (scale 5222/5223, shift 1) got a 2450 x 910
 *   window where it needs 4896 x 1816 pixels; every L FINE+RAW shot hung in
 *   record_prepare_capture_compression. */
static unsigned int covering_extent(struct FM_warp_axis *axis)
{
    unsigned int span = ((axis->length - 1) * axis->scale + 4095) / 4096;
    unsigned int extent = (span + 1) << axis->shift;
    extent = (extent + axis->alignment - 1) & ~(axis->alignment - 1);
    if (extent <= axis->source) return extent;
    /* A full-frame axis cannot grow: shorten the step so the span ends on
     * the last addressable limit instead (a sub-0.1% scale change). */
    extent = axis->source & ~(step(axis) - 1);
    axis->scale = ((extent >> axis->shift) - 1) * 4096 / (axis->length - 1);
    return extent;
}

/* Lens correction (ImageRadialResult) moves each sample radially from the
 * linear position by a factor that varies with radius. Barrel correction
 * scaled to keep the corners in the frame moves the middle of each edge
 * outward, past the linear span: with a window of only that span, the top
 * and bottom centers of a 1.85:1 X-E2S 1.11 FINE+RAW JPEG read outside it
 * and encoded green (XC35mmF2). Keep the widest window
 * centered on the crop instead; for a centered crop that is stock's own. */
static unsigned int widest_extent(const struct FM_warp_axis *axis, unsigned int covering)
{
    int offset = center_offset(axis);
    int limit = (int)axis->source_max - (offset < 0 ? -offset : offset);
    unsigned int extent;
    if (limit <= 0) return covering;
    extent = ((((unsigned int)limit >> axis->shift) + 1) << axis->shift) & ~(step(axis) - 1);
    if (extent > axis->source) extent = axis->source & ~(step(axis) - 1);
    return extent > covering ? extent : covering;
}

unsigned int FM_warp_window_extent(struct FM_warp_axis *axis, int corrected)
{
    unsigned int extent = covering_extent(axis);
    return corrected ? widest_extent(axis, extent) : extent;
}

unsigned int FM_warp_window_start(const struct FM_warp_axis *axis, unsigned int extent)
{
    unsigned int limit = ((extent >> axis->shift) - 1) << axis->shift;
    int first = ((int)axis->source_max - (int)limit + center_offset(axis)) / 2;
    if (first < 0) first = 0;
    if ((unsigned int)first + extent > axis->source) first = (int)(axis->source - extent);
    return (unsigned int)first;
}

unsigned int FM_warp_saved_span(unsigned int source, unsigned int full, unsigned int saved, unsigned int *start)
{
    unsigned int span = source, scale;
    if (saved < full) {
        scale = (source * 4096 + full - 1) / full;
        span = ((saved - 1) * scale + 4095) / 4096 + 1;
    }
    *start = (source - span + 1) / 2;
    return span;
}
