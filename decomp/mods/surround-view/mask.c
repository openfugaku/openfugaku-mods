/* Outside Frame Display. The display owns its alignment, independent of the
 * encoder. The same composition routine applies zoom before the aspect crop. */
#include "mask.h"
#include "fm_capture_formats.h"
#include "framing_guides.h"

int FM_Surround_plan(struct FM_SurroundMask *mask, unsigned int width, unsigned int height,
                     unsigned int aspect, unsigned int zoom, enum FM_SurroundStyle style,
                     const struct FM_CaptureFormatsGeometry *saved)
{
    unsigned short pair[2];
    if (aspect == FM_SURROUND_AUTO_ASPECT) {
        pair[0] = saved->aspect_width;
        pair[1] = saved->aspect_height;
    } else if (!FM_CaptureFormats_aspect(aspect, pair)) {
        return 0;
    }
    if (!zoom)
        zoom = saved->zoom;
    if ((unsigned int)style > FM_SURROUND_LINE ||
        (!pair[0] && zoom == 100) || width > 16384 || height > 16384)
        return 0;
    int left, top, w, h;
    framing_guides_area(width, height, &left, &top, &w, &h);
    struct FM_crop_composition choice = {pair[0], pair[1], zoom, 100, 0};
    struct FM_crop_layout layout;
    if (!FM_crop_compose(w, h, (struct FM_crop_alignment){2, 2}, &choice, &layout))
        return 0;
    layout.picture.left += left;
    /* Display rows have no chroma alignment constraint. A two-row crop
     * (e.g. 7:6 at 960x640) needs one line on each side of the picture. */
    layout.picture.top = top + ((unsigned int)h - layout.picture.height) / 2;
    mask->area = (struct FM_crop_rect){left, top, w, h};
    mask->picture = layout.picture;
    mask->color = style == FM_SURROUND_LINE ? 0xffffffd0u : style == FM_SURROUND_DIM ? 0x80u : 0xffu;
    mask->thickness = style == FM_SURROUND_LINE ? (width < 960 ? 2 : width / 480) : 0;
    return 1;
}

unsigned int FM_Surround_row(void *self, unsigned int y, struct osd_rle_span *out)
{
    const struct FM_SurroundMask *mask = self;
    struct FM_crop_rect a = mask->area, p = mask->picture;
    if (y < a.top || y >= a.top + a.height)
        return 0;
    unsigned int end = a.left + a.width, right = p.left + p.width;
    unsigned int bottom = p.top + p.height, t = mask->thickness;
    unsigned int l0 = a.left, l1 = p.left, r0 = right, r1 = end;
    int full = y < p.top || y >= bottom;
    if (t) {
        /* Draw only edges on axes that were cropped, across the full 3:2 area. */
        unsigned int half = t / 2;
        full = p.height < a.height &&
               (y + half - p.top < t || y + half - bottom < t);
        if (!full && p.width == a.width)
            return 0;
        l0 = p.left > a.left + half ? p.left - half : a.left;
        l1 = p.left + t - half;
        r0 = right > half ? right - half : 0;
        r1 = right + t - half < end ? right + t - half : end;
    }
    if (full || l1 >= r0) {
        out[0] = (struct osd_rle_span){a.left, end, mask->color};
        return 1;
    }
    unsigned int n = 0;
    if (l0 < l1)
        out[n++] = (struct osd_rle_span){l0, l1, mask->color};
    if (r0 < r1)
        out[n++] = (struct osd_rle_span){r0, r1, mask->color};
    return n;
}
