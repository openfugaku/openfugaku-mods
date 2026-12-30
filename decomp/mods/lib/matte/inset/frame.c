#include "fm_matte_frame.h"

/* 32-bit products throughout: the largest is width x height x (100 + 2 x percent). */
static bool fits(uint32_t width, uint32_t height)
{
    return width >= 16 && height >= 8 && width <= FM_MATTE_FRAME_MAX_SIDE &&
           height <= FM_MATTE_FRAME_MAX_SIDE &&
           width <= UINT32_MAX / (100 + 2 * FM_MATTE_FRAME_MAX_PERCENT) / height;
}

static uint32_t distance(uint32_t a, uint32_t b)
{
    return a > b ? a - b : b - a;
}

/* The even border. `along` is the picture's longer side and `across` the shorter one, which is
 * the side that limits the window. Rounding the window to the encoder's steps would bend the
 * photo's proportions or leave unequal borders, so the short side gives way in steps until the
 * long one falls close to a step. */
static bool even_border(uint32_t along, uint32_t across, uint32_t along_step, uint32_t across_step,
                        uint32_t percent, unsigned int *window_along, unsigned int *window_across,
                        unsigned int *border)
{
    enum { TRIES = 24, CLOSE = 2 };        /* rows: one part in 1500 of the smallest photo */
    uint32_t both = 100 + 2 * percent, best = UINT32_MAX;
    for (uint32_t k = 0; k < TRIES; ++k) {
        uint32_t short_side = across / across_step * across_step;
        if (short_side <= k * across_step + across_step)
            break;
        short_side -= k * across_step;
        uint32_t long_side = short_side * along * both / (100 * across + 2 * percent * along);
        long_side = (long_side + along_step / 2) / along_step * along_step;
        if (long_side > along)
            long_side = along / along_step * along_step;
        /* The nearest even number of pixels: the photo starts on a whole chroma pair. */
        uint32_t side = (percent * long_side + both) / (2 * both) * 2;
        if (!side)
            side = 2;
        if (short_side <= 2 * side + 2 || long_side <= 2 * side + 2)
            continue;
        uint32_t error = distance((long_side - 2 * side) * across, (short_side - 2 * side) * along) / along;
        if (error < best) {
            best = error;
            *window_along = long_side;
            *window_across = short_side;
            *border = side;
        }
        if (best < CLOSE)
            break;
    }
    return best != UINT32_MAX;
}

static uint32_t smaller(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

/* A photo of this size in the middle of `outer`, from a whole chroma pair on. */
static struct FM_crop_rect in_middle(struct FM_crop_rect outer, uint32_t width, uint32_t height)
{
    return (struct FM_crop_rect){outer.left + (outer.width - width) / 4 * 2, outer.top + (outer.height - height) / 2,
                                 width, height};
}

/* The window in the middle of the picture and the photo in the middle of the window. */
static bool centered(uint32_t width, uint32_t height, struct FM_crop_rect window, struct FM_crop_rect photo,
                     struct FM_crop_layout *out)
{
    if (photo.width < 4 || photo.height < 2)
        return false;
    window.left = (width - window.width) / 2 / 8 * 8;
    window.top = (height - window.height) / 2;
    *out = (struct FM_crop_layout){.picture = {0, 0, width, height}, .window = window,
                                   .photo = in_middle(window, photo.width, photo.height)};
    return true;
}

bool FM_MatteFrame_scaled(uint32_t width, uint32_t height, uint32_t percent, struct FM_crop_layout *out)
{
    enum { STEP = 4, TRIES = 5 };       /* a photo in steps of 4 has an even border: it starts on a whole chroma pair */
    struct FM_crop_rect window = {0}, photo = {0};
    uint32_t best = UINT32_MAX;
    if (!out || !fits(width, height) || !percent || percent > FM_MATTE_FRAME_MAX_PERCENT)
        return false;
    window.width = width / 16 * 16;
    window.height = height / 8 * 8;
    const uint32_t both = 100 + 2 * percent, nearest = (100 * window.width / both + STEP / 2) / STEP * STEP;
    /* The nearest one within half a row of the picture's proportions, else the best. */
    for (uint32_t k = 0; k < TRIES && 2 * best > width; ++k) {
        const uint32_t away = (k + 1) / 2 * STEP;
        if (!(k & 1) && nearest <= away)
            continue;
        const uint32_t across = k & 1 ? nearest + away : nearest - away;
        const uint32_t down = (across * height + width) / (2 * width) * 2;
        const uint32_t error = distance(across * height, down * width);
        if (across + 4 > window.width || down + 2 > window.height || error >= best)
            continue;
        best = error;
        photo.width = across;
        photo.height = down;
    }
    return best != UINT32_MAX && centered(width, height, window, photo, out);
}

bool FM_MatteFrame_plan(uint32_t width, uint32_t height, uint32_t percent, uint32_t ratio_width,
                        uint32_t ratio_height, struct FM_crop_layout *out)
{
    struct FM_crop_rect window = {0}, photo = {0};
    if (!out || !fits(width, height) || !percent || percent > FM_MATTE_FRAME_MAX_PERCENT ||
        !ratio_width != !ratio_height || ratio_width > 1024 || ratio_height > 1024)
        return false;
    if (!ratio_width) {
        unsigned int border;
        if (width >= height ? !even_border(width, height, 16, 8, percent, &window.width, &window.height, &border)
                            : !even_border(height, width, 8, 16, percent, &window.height, &window.width, &border))
            return false;
        photo.width = window.width - 2 * border;
        photo.height = window.height - 2 * border;
    } else {
        window.width = width / 16 * 16;
        window.height = height / 8 * 8;
        if (width * ratio_height > height * ratio_width)
            window.width = smaller((window.height * ratio_width / ratio_height + 8) / 16 * 16, window.width);
        else
            window.height = smaller((window.width * ratio_height / ratio_width + 4) / 8 * 8, window.height);
        /* The widest photo with room for the border left and right, and the widest with room
         * for it above and below. */
        uint32_t longer = width > height ? width : height;
        uint32_t by_width = window.width * (100 * width / 4) / ((100 * width + 2 * percent * longer) / 4);
        uint32_t by_height = window.height * (100 * width / 4) / ((100 * height + 2 * percent * longer) / 4);
        photo.width = smaller(by_width, by_height) / 4 * 4;
        photo.height = (photo.width * height + width / 2) / width / 2 * 2;
        if (window.width < photo.width + 4 || window.height < photo.height + 2)
            return false;
    }
    return centered(width, height, window, photo, out);
}

/* `share` / `of` in the nearest whole step, at least one. */
static uint32_t steps(uint32_t share, uint32_t of, uint32_t step)
{
    const uint32_t n = (share + of * step / 2) / (of * step) * step;
    return n ? n : step;
}

bool FM_MatteFrame_around(uint32_t width, uint32_t height, uint32_t percent, bool as_photo, uint32_t ratio_width,
                          uint32_t ratio_height, struct FM_crop_layout *out)
{
    enum { ACROSS = 8, DOWN = 4 };
    if (!out || !fits(width, height) || (width & 15) || (height & 7) || !percent || percent > FM_MATTE_FRAME_MAX_PERCENT ||
        !ratio_width != !ratio_height || ratio_width > 1024 || ratio_height > 1024 || (as_photo && ratio_width))
        return false;
    const uint32_t longer = width > height ? width : height;
    uint32_t side = steps((as_photo ? width : longer) * percent, 100, ACROSS);
    uint32_t end = as_photo ? steps(height * percent, 100, DOWN) : side;
    if (ratio_width) {
        const uint32_t w = width + 2 * side, h = height + 2 * end;
        if (w * ratio_height > h * ratio_width) {
            const uint32_t wide = steps(w * ratio_height - height * ratio_width, 2 * ratio_width, DOWN);
            end = wide > end ? wide : end;
        } else {
            const uint32_t wide = steps(h * ratio_width - width * ratio_height, 2 * ratio_height, ACROSS);
            side = wide > side ? wide : side;
        }
    }
    /* A file whose width is a multiple of 32 can be decoded at half size into rows of a multiple of 16 pixels, as the X-T4's
     * playback counts them (its decoder leaves nothing between rows). The other sides follow, so that the border stays even. */
    if ((width + 2 * side) & 31) {
        side += ACROSS;
        if (as_photo)
            end = steps(height * side, width, DOWN);
        else if (!ratio_width)
            end = side;
    }
    if (as_photo && ((height + 2 * end) & 15))
        end += DOWN;                    /* the same for its rows, which are counted in eights */
    *out = (struct FM_crop_layout){
        .picture = {0, 0, width, height}, .window = {0, 0, width + 2 * side, height + 2 * end}, .photo = {side, end, width, height},
    };
    return true;
}

/* a / b < c / d */
static bool below(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    return a * d < c * b;
}

bool FM_MatteFrame_small(const struct FM_crop_layout *layout, struct FM_crop_rect saved, uint32_t plane_width,
                         uint32_t plane_height, uint32_t frame_width, uint32_t frame_height,
                         struct FM_crop_layout *out)
{
    struct FM_crop_rect whole, picture, window, photo;
    if (!layout || !out || !fits(plane_width, plane_height) || frame_width > 1024 || frame_height > 1024 ||
        !frame_width || !frame_height || (frame_width & 15) || (frame_height & 7) || !saved.width || !saved.height ||
        saved.width > plane_width || saved.left > plane_width - saved.width || saved.height > plane_height ||
        saved.top > plane_height - saved.height || layout->window.width > FM_MATTE_FRAME_MAX_SIDE ||
        layout->window.height > FM_MATTE_FRAME_MAX_SIDE || !layout->photo.width || !layout->photo.height ||
        layout->photo.width > layout->window.width || layout->photo.height > layout->window.height)
        return false;
    /* The plane in the frame, in the steps stock leaves between it and its black bars. */
    if (plane_width * frame_height >= plane_height * frame_width) {
        whole.width = frame_width;
        whole.height = frame_width * plane_height / plane_width / 8 * 8;
    } else {
        whole.height = frame_height;
        whole.width = frame_height * plane_width / plane_height / 16 * 16;
    }
    if (whole.height > frame_height)
        whole.height = frame_height;
    whole.left = (frame_width - whole.width) / 2;
    whole.top = (frame_height - whole.height) / 2;
    picture.left = whole.left + saved.left * whole.width / plane_width / 2 * 2;
    picture.top = whole.top + saved.top * whole.height / plane_height;
    picture.width = saved.width * whole.width / plane_width / 2 * 2;
    picture.height = saved.height * whole.height / plane_height;

    /* The largest scale n / d at which the window fits the frame and the photo the picture. */
    const struct { uint32_t room, side; } limits[] = {
        {frame_width, layout->window.width}, {frame_height, layout->window.height},
        {picture.width, layout->photo.width}, {picture.height, layout->photo.height},
    };
    uint32_t n = limits[0].room, d = limits[0].side;
    for (unsigned int i = 1; i < sizeof limits / sizeof *limits; ++i)
        if (below(limits[i].room, limits[i].side, n, d)) {
            n = limits[i].room;
            d = limits[i].side;
        }
    window.width = layout->window.width * n / d / 2 * 2;
    window.height = layout->window.height * n / d / 2 * 2;
    photo.width = layout->photo.width * n / d / 2 * 2;
    photo.height = layout->photo.height * n / d / 2 * 2;
    /* A border stays visible, and equal on opposite sides, at any size. */
    if (window.width < 8 || window.height < 8)
        return false;
    if (photo.width > window.width - 4)
        photo.width = window.width - 4;
    if (photo.height > window.height - 2)
        photo.height = window.height - 2;
    photo.width -= (window.width - photo.width) & 2;
    window.left = (frame_width - window.width) / 4 * 2;
    window.top = (frame_height - window.height) / 2;
    photo = in_middle(window, photo.width, photo.height);
    /* Rounding can leave the photo a pixel outside the picture it is made from. */
    if (photo.left < picture.left) {
        picture.width += picture.left - photo.left;
        picture.left = photo.left;
    }
    if (photo.top < picture.top) {
        picture.height += picture.top - photo.top;
        picture.top = photo.top;
    }
    if (photo.left + photo.width > picture.left + picture.width)
        picture.width = photo.left + photo.width - picture.left;
    if (photo.top + photo.height > picture.top + picture.height)
        picture.height = photo.top + photo.height - picture.top;
    *out = (struct FM_crop_layout){.picture = picture, .window = window, .photo = photo};
    return true;
}

bool FM_MatteFrame_canvas(struct FM_crop_rect canvas, uint32_t border, struct FM_crop_layout *out)
{
    uint32_t width = canvas.width, height = canvas.height;
    uint32_t edge = (uint32_t)(((uint64_t)width * border + 500u) / 1000u) & ~1u;
    if ((width & 1u) || !edge || 2u * edge + 2u > width || 2u * edge + 2u > height)
        return false;
    /* One factor for both axes: the tighter of (width - 2 edge) / width and (height - 2 edge) / height. */
    uint32_t inner_w = width - 2u * edge, inner_h = height - 2u * edge;
    if ((uint64_t)inner_w * height <= (uint64_t)inner_h * width)
        inner_h = (uint32_t)((uint64_t)height * inner_w / width);
    else
        inner_w = (uint32_t)((uint64_t)width * inner_h / height);
    inner_w &= ~1u;
    if (inner_w < 2u || inner_h < 2u)
        return false;
    *out = (struct FM_crop_layout){.picture = canvas, .window = canvas, .photo = in_middle(canvas, inner_w, inner_h),
                                   .output_height = height};
    return true;
}
