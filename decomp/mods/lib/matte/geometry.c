#include "matte.h"
#include "fm_color.h"
#include <string.h>

static unsigned int gcd(unsigned int first, unsigned int second)
{
    while (second) {
        unsigned int remainder = first % second;
        first = second;
        second = remainder;
    }
    return first;
}

static unsigned int round_up(unsigned int value, unsigned int alignment)
{
    return value + (alignment - 1 - (value - 1) % alignment);
}

/* Q16 scale of one canvas axis, aligned the way the stock resize engine
 * requires: a multiple of 16 wide and 8 high. */
static unsigned int scaled_extent(unsigned int value, unsigned int scale,
                                  unsigned int alignment)
{
    unsigned long long scaled = ((unsigned long long)value * scale + 65535) / 65536;
    if (!scaled) scaled = 1;
    return (unsigned int)((scaled + alignment - 1) / alignment * alignment);
}

static unsigned int scaled_side(unsigned int value, unsigned int scale)
{
    return (unsigned int)(((unsigned long long)value * scale + 65535) / 65536);
}

/* One uniform Q16 scale of the source and all four borders. Rounding each
 * side up keeps at least the requested border before the canvas alignment
 * gives the remainder back to the two sides. */
static void scaled_layout(unsigned int source_width, unsigned int source_height,
                          unsigned int left, unsigned int right,
                          unsigned int top, unsigned int bottom,
                          unsigned int scale, const struct matte_limits *limits,
                          unsigned int *width, unsigned int *height,
                          unsigned int *content_width, unsigned int *content_height)
{
    unsigned int w = scaled_extent(source_width, scale, limits->width_alignment);
    unsigned int h = scaled_extent(source_height, scale, limits->height_alignment);
    w = round_up(w + scaled_side(left, scale) + scaled_side(right, scale),
                 limits->width_alignment);
    h = round_up(h + scaled_side(top, scale) + scaled_side(bottom, scale),
                 limits->height_alignment);
    *width = w;
    *height = h;
    *content_width = scaled_extent(source_width, scale, limits->width_alignment);
    *content_height = scaled_extent(source_height, scale, limits->height_alignment);
}

int matte_ratio_normalize(struct matte_ratio *ratio)
{
    unsigned int divisor;
    if (!ratio || !ratio->width || !ratio->height) return 0;
    divisor = gcd(ratio->width, ratio->height);
    ratio->width = (unsigned short)(ratio->width / divisor);
    ratio->height = (unsigned short)(ratio->height / divisor);
    return 1;
}

int matte_ratio_equal(struct matte_ratio first, struct matte_ratio second)
{
    return first.width && first.height && second.width && second.height &&
        (unsigned int)first.width * second.height ==
        (unsigned int)second.width * first.height;
}

static int add_border(unsigned int source, struct matte_size size,
                      unsigned int larger, unsigned int *out)
{
    unsigned long long border, result;
    if (size.kind == MATTE_SIZE_PIXELS) {
        border = size.value;
    } else {
        if (size.value > 100) return -22;
        border = ((unsigned long long)larger * size.value + 99) / 100;
    }
    if (border > 0x7fffffffu) return -22;
    result = (unsigned long long)source + 2 * border;
    if (result > 0xffffffffu) return -22;
    *out = (unsigned int)result;
    return 0;
}

int matte_geometry_compute(unsigned int source_width, unsigned int source_height,
                           struct matte_size size, const struct matte_ratio *ratio,
                           unsigned int fit_pixels,
                           const struct matte_limits *limits,
                           struct matte_geometry *out)
{
    struct matte_ratio wanted;
    struct matte_geometry result;
    unsigned int width, height, larger, border_width, border_height;
    unsigned int content_width, content_height, target_pixels, scale = 65536;
    unsigned int base_left, base_right, base_top, base_bottom;
    unsigned long long bytes;
    int status;
    if (!out || !limits || !source_width || !source_height ||
        !limits->width_alignment || !limits->height_alignment ||
        !limits->maximum_pixels ||
        limits->width_alignment > 64 || limits->height_alignment > 64 ||
        source_width > limits->maximum_width || source_height > limits->maximum_height)
        return -22;
    memset(out, 0, sizeof *out);
    memset(&result, 0, sizeof result);
    larger = source_width > source_height ? source_width : source_height;
    if ((status = add_border(source_width, size, larger, &border_width)) ||
        (status = add_border(source_height, size, larger, &border_height)))
        return status;
    border_width = (border_width + limits->width_alignment - 1) /
        limits->width_alignment * limits->width_alignment;
    border_height = (border_height + limits->height_alignment - 1) /
        limits->height_alignment * limits->height_alignment;
    width = border_width;
    height = border_height;
    if (ratio) {
        wanted = *ratio;
        if (!matte_ratio_normalize(&wanted)) return -22;
        if ((unsigned long long)width * wanted.height <
            (unsigned long long)height * wanted.width) {
            unsigned long long product = (unsigned long long)height * wanted.width;
            if (product > 0xffffffffu * wanted.height) return -22;
            width = round_up((unsigned int)((product + wanted.height - 1) / wanted.height),
                             limits->width_alignment);
        } else {
            unsigned long long product = (unsigned long long)width * wanted.height;
            if (product > 0xffffffffu * wanted.width) return -22;
            height = round_up((unsigned int)((product + wanted.width - 1) / wanted.width),
                              limits->height_alignment);
        }
    }
    if (width < source_width || height < source_height) return -22;
    base_left = (width - source_width) / 2;
    base_right = width - source_width - base_left;
    base_top = (height - source_height) / 2;
    base_bottom = height - source_height - base_top;
    target_pixels = fit_pixels && fit_pixels < limits->maximum_pixels ?
        fit_pixels : limits->maximum_pixels;
    content_width = source_width;
    content_height = source_height;
    if ((unsigned long long)width * height > target_pixels) {
        /* SHRINK TO FIT: scale the whole layout by one Q16 factor so the
         * photograph keeps the requested border proportions and the canvas
         * stays within the shot's own pixel count. */
        unsigned int low = 1, high = 65535, best = 0;
        if (!fit_pixels) return -22;
        while (low <= high) {
            unsigned int middle = low + (high - low) / 2;
            unsigned int w, h, cw, ch;
            scaled_layout(source_width, source_height, base_left, base_right,
                          base_top, base_bottom, middle, limits, &w, &h, &cw, &ch);
            if (w <= limits->maximum_width && h <= limits->maximum_height &&
                (unsigned long long)w * h <= target_pixels &&
                (unsigned long long)w * 2 * h <= limits->maximum_bytes) {
                best = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        if (!best) return -22;
        /* Alignment steps can make the predicate jump; take any larger
         * factor next to the bisection answer that also fits. */
        while (best < 65535) {
            unsigned int next = best + 1;
            unsigned int w, h, cw, ch;
            scaled_layout(source_width, source_height, base_left, base_right,
                          base_top, base_bottom, next, limits, &w, &h, &cw, &ch);
            if (w > limits->maximum_width || h > limits->maximum_height ||
                (unsigned long long)w * h > target_pixels ||
                (unsigned long long)w * 2 * h > limits->maximum_bytes) break;
            best = next;
        }
        scale = best;
        scaled_layout(source_width, source_height, base_left, base_right,
                      base_top, base_bottom, scale, limits, &width, &height,
                      &content_width, &content_height);
        if (content_width > width || content_height > height) return -22;
    } else if (width > limits->maximum_width || height > limits->maximum_height ||
               (unsigned long long)width * height > limits->maximum_pixels) {
        return -22;
    }
    result.left = (width - content_width) / 2;
    result.right = width - content_width - result.left;
    result.top = (height - content_height) / 2;
    result.bottom = height - content_height - result.top;
    result.width = width;
    result.height = height;
    result.stride = width * 2u;
    result.source_width = source_width;
    result.source_height = source_height;
    result.content_width = content_width;
    result.content_height = content_height;
    bytes = (unsigned long long)result.stride * height;
    if (bytes > limits->maximum_bytes || bytes > 0xffffffffu) return -22;
    result.bytes = (unsigned int)bytes;
    *out = result;
    return 0;
}

unsigned int matte_packed_word(struct matte_rgb color)
{
    return fm_color_rgb_to_yuyv601_word(color.red, color.green, color.blue);
}

unsigned int matte_fill(unsigned char *destination, unsigned int stride,
                        unsigned int height, struct matte_rgb color)
{
    unsigned int row, word = matte_packed_word(color), pairs;
    if (!destination || !stride || (stride & 1)) return 0;
    pairs = stride / 4;
    for (row = 0; row < height; ++row) {
        unsigned int *line = (unsigned int *)(destination + (unsigned long long)row * stride);
        unsigned int pair;
        for (pair = 0; pair < pairs; ++pair) line[pair] = word;
    }
    return word;
}
