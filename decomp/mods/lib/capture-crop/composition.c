#include "fm_crop_composition.h"
#include "fm_aspect_margins.h"

/* Integer construction derived from openfugaku/fuji-xcape, xpan.c at
 * 8a8e7682edbe19ab14f2c38f6350ca220d464342. Alignment and selection policy
 * are explicit inputs here. See README.md for scope and differences. */
static int center_height(struct FM_crop_rect *r, unsigned int height, unsigned int keep)
{
    if (!keep || keep > height) return 0;
    r->top += ((height - keep) / 2) & ~1u;
    r->height = keep;
    return 1;
}

/* A canvas inside the picture and the whole picture scaled into it. The photo keeps the picture's
 * proportions, so borders of one width need a canvas cut on its longer sides:
 * cut = border * (longer - shorter) / shorter, a whole number of `grid` there and nothing on a square. */
static int matte(struct FM_crop_layout *g, unsigned int thousandths, unsigned int step, unsigned int row)
{
    const struct FM_crop_rect r = g->picture;
    int portrait = r.height > r.width;
    unsigned int longer = portrait ? r.height : r.width, shorter = portrait ? r.width : r.height;
    unsigned int grid = portrait ? row : step, span = longer - shorter;
    unsigned int border = (r.width * thousandths / 1000u) & ~1u, widest = (shorter - 1) / 4 & ~1u;
    unsigned int steps, trim, scaled;
    if (border < 2) border = 2;
    /* The widest border leaves the photo half of the picture's shorter side. */
    if (border > widest) border = widest;
    if (!border) return 0;
    steps = (unsigned int)(((unsigned long long)border * span * 2 +
        (unsigned long long)shorter * grid) / (2ull * shorter * grid));
    trim = steps * grid;
    /* One step of the cut widens equal borders by grid * shorter / span. A shape near a square makes
     * that more than the whole border: keep the chosen border on the longer axis there, and let the
     * other one differ by at most half of `grid`. */
    if ((unsigned long long)shorter * grid <= (unsigned long long)border * span)
        border = (unsigned int)(((unsigned long long)shorter * trim + span) / (2ull * span)) * 2;
    if (2 * trim >= longer || 4 * border >= longer - 2 * trim) return 0;
    if (portrait) {
        g->window.top += trim; g->window.height -= 2 * trim;
        g->photo.top = g->window.top + border;
        g->photo.height = g->window.height - 2 * border;
        scaled = FM_aspect_nearest(g->photo.height * r.width, r.height, 2);
        if (!scaled || scaled > r.width) return 0;
        g->photo.left = r.left + ((r.width - scaled) / 2 & ~1u);
        g->photo.width = scaled;
        return 1;
    }
    g->window.left += trim; g->window.width -= 2 * trim;
    g->photo.left = g->window.left + border;
    g->photo.width = g->window.width - 2 * border;
    return center_height(&g->photo, r.height, FM_aspect_nearest(g->photo.width * r.height, r.width, 2));
}

int FM_crop_compose(unsigned int width, unsigned int height,
                    struct FM_crop_alignment alignment,
                    const struct FM_crop_composition *s, struct FM_crop_layout *out)
{
    struct FM_crop_layout g;
    struct FM_crop_rect r = {0, 0, width, height};
    unsigned int step = alignment.left, row = alignment.height, keep, left;
    if (!s || !out || !width || !height || width > 16384 || height > 16384 ||
        step < 2 || step > 256 || (step & 1) || row < 2 || row > 256 || (row & 1) ||
        s->aspect_width > 65535 || s->aspect_height > 65535 ||
        (!s->aspect_width != !s->aspect_height) ||
        s->digital_crop < 100 || s->digital_crop > 10000 ||
        s->desqueeze < 100 || s->desqueeze > 10000 || s->matte_border > 249)
        return 0;
    if (s->digital_crop > 100) {
        unsigned int want = width * 100u / s->digital_crop;
        left = ((width - want) / 2 + step / 2) / step * step;
        if (!left || 2 * left >= width) return 0;
        r.left = left; r.width = width - 2 * left;
        keep = FM_aspect_nearest(r.width * height, width, row);
        if (!center_height(&r, height, keep)) return 0;
    }
    if (s->aspect_width &&
        !FM_aspect_fit_margins(&r, s->aspect_width, s->aspect_height, step, row))
        return 0;
    g.picture = g.window = g.photo = r;
    if (s->matte_border && !matte(&g, s->matte_border, step, row)) return 0;
    g.output_height = g.window.height;
    if (s->desqueeze > 100) {
        /* Match the two rounding stages used for the source's saved JPEG. */
        keep = (g.window.height * 100u + s->desqueeze / 2) / s->desqueeze;
        keep = ((keep + row / 2) / row) * row;
        if (!keep || keep >= g.window.height) return 0;
        g.output_height = keep;
    }
    *out = g;
    return 1;
}

/* Map both edges of the saved window, including any encoder alignment
 * and matte adjustment, into the picture area of a stock preview. */
int FM_crop_preview(unsigned int source_width, unsigned int source_height,
                    struct FM_crop_rect window, struct FM_crop_rect picture,
                    struct FM_crop_rect *out)
{
    if (!source_width || !source_height || source_width > 16384 || source_height > 16384 ||
        !out || !window.width || !window.height ||
        window.width > source_width || window.left > source_width - window.width ||
        window.height > source_height || window.top > source_height - window.height ||
        !picture.width || picture.width > 16384 || !picture.height || picture.height > 16384 ||
        picture.top > 16384 - picture.height || picture.left > 16384 - picture.width ||
        (picture.left | picture.width) & 1u)
        return 0;
    unsigned int left = (window.left * picture.width / source_width) & ~1u;
    unsigned int right = ((window.left + window.width) * picture.width / source_width) & ~1u;
    unsigned int top = window.top * picture.height / source_height;
    unsigned int bottom = (window.top + window.height) * picture.height / source_height;
    if (left == right || top == bottom)
        return 0;
    *out = (struct FM_crop_rect){picture.left + left, picture.top + top, right - left, bottom - top};
    return 1;
}
