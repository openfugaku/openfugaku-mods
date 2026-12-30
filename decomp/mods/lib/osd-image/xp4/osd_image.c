/* lib/osd-image on the X-Processor 4 (X-T3): see include/x70_osd_frame.h. */
#include "x70_osd_frame.h"

static unsigned int *frame_pixels;
static unsigned int frame_width, frame_height, frame_display, frame_stride;
/* The frame columns [window_left, window_right) of rows [window_top, window_bottom) that have
 * pixels: the whole frame, or the window of x70_osd_frame_window. frame_pixels holds pixel
 * (window_left, window_top). */
static int window_left, window_top, window_right, window_bottom, windowed;
/* The rectangle drawn in the current frame: columns [dirty_left, dirty_right) of rows
 * [dirty_top, dirty_bottom), empty while top >= bottom. */
static int dirty_left, dirty_top, dirty_right, dirty_bottom;
/* The rows any drawing function has touched, one bit a row (rows below DIRTY_ROW_LIMIT): a caller that
 * hashes or cleans what was drawn can skip the rows between two separate shapes. */
#define DIRTY_ROW_WORDS 32
static unsigned int dirty_row_bits[DIRTY_ROW_WORDS];

static void mark_dirty(int left, int top, int right, int bottom)
{
    for (int row = top < 0 ? 0 : top; row < bottom && row < DIRTY_ROW_WORDS * 32; row++)
        dirty_row_bits[row >> 5] |= 1u << (row & 31);
    if (dirty_top >= dirty_bottom) {
        dirty_left = left; dirty_top = top; dirty_right = right; dirty_bottom = bottom;
        return;
    }
    if (left < dirty_left) dirty_left = left;
    if (top < dirty_top) dirty_top = top;
    if (right > dirty_right) dirty_right = right;
    if (bottom > dirty_bottom) dirty_bottom = bottom;
}
/* The painters' coordinate space, stretched over the whole frame (x70_osd_frame_layout). */
static unsigned int layout_width, layout_height;

/* Exact x / 255 for x <= 255 * 255. */
static unsigned int divide_255(unsigned int x)
{
    x += 128;
    return (x + (x >> 8)) >> 8;
}

static unsigned int mix(unsigned int destination, unsigned int source, unsigned int alpha)
{
    return divide_255(source * alpha + destination * (255 - alpha));
}

/* A frame word holds memory bytes A,B,G,R: alpha in bits 0..7, then blue, green, red. */
static unsigned int frame_from_argb(unsigned int argb) { return argb << 8 | argb >> 24; }
static unsigned int argb_from_frame(unsigned int frame) { return frame >> 8 | frame << 24; }

/* Straight-alpha source over a premultiplied destination, both ARGB. */
static unsigned int over(unsigned int destination, unsigned int source)
{
    unsigned int alpha = source >> 24;
    if (alpha == 255) return source;
    if (alpha == 0) return destination;
    /* result alpha = a + da * (1 - a); result color = c * a + dc * (1 - a), premultiplied */
    unsigned int out_alpha = alpha + divide_255((destination >> 24) * (255 - alpha));
    unsigned int red = mix((destination >> 16) & 255, (source >> 16) & 255, alpha);
    unsigned int green = mix((destination >> 8) & 255, (source >> 8) & 255, alpha);
    unsigned int blue = mix(destination & 255, source & 255, alpha);
    return out_alpha << 24 | red << 16 | green << 8 | blue;
}

unsigned int x70_osd_blend(unsigned int destination, unsigned int source)
{
    unsigned int alpha = source >> 24;
    if (alpha == 0) return destination;
    return frame_from_argb(over(argb_from_frame(destination), source));
}

/* The premultiplied frame pixel over the straight-alpha ARGB underlay. */
static unsigned int blend_under(unsigned int frame, unsigned int underlay)
{
    unsigned int pixel = argb_from_frame(frame);
    unsigned int frame_alpha = pixel >> 24, alpha = underlay >> 24, out = 0;
    if (frame_alpha == 255) return frame;
    for (int shift = 0; shift < 24; shift += 8) {
        unsigned int channel = (pixel >> shift & 255)
            + divide_255(divide_255((underlay >> shift & 255) * alpha) * (255 - frame_alpha));
        out |= (channel > 255 ? 255 : channel) << shift;
    }
    return frame_from_argb((frame_alpha + divide_255(alpha * (255 - frame_alpha))) << 24 | out);
}

void x70_osd_frame_begin(void *pixels, unsigned int width, unsigned int height, unsigned int display)
{
    frame_pixels = pixels;
    frame_width = width;
    frame_stride = width;
    dirty_left = dirty_top = dirty_right = dirty_bottom = 0;
    for (int i = 0; i < DIRTY_ROW_WORDS; i++) dirty_row_bits[i] = 0;
    frame_height = height;
    frame_display = display;
    layout_width = width;
    layout_height = height;
    window_left = window_top = windowed = 0;
    window_right = (int)width;
    window_bottom = (int)height;
}

void x70_osd_frame_window(void *pixels, int left, int top, unsigned int width, unsigned int height)
{
    if (!frame_pixels || !pixels || !width || !height || left < 0 || top < 0 ||
        left + (int)width > (int)frame_width || top + (int)height > (int)frame_height) return;
    frame_pixels = pixels;
    frame_stride = width;
    window_left = left;
    window_top = top;
    window_right = left + (int)width;
    window_bottom = top + (int)height;
    windowed = 1;
}

void x70_osd_frame_layout(unsigned int width, unsigned int height)
{
    if (!frame_pixels || !width || !height) return;
    layout_width = width;
    layout_height = height;
}

void x70_osd_frame_stride(unsigned int stride)
{
    if (frame_pixels && !windowed && stride >= frame_width) frame_stride = stride;
}

void x70_osd_frame_dirty_rows(int *top, int *bottom)
{
    *top = dirty_top;
    *bottom = dirty_bottom;
}

void x70_osd_frame_dirty_rect(int *left, int *top, int *right, int *bottom)
{
    *left = dirty_left;
    *top = dirty_top;
    *right = dirty_right;
    *bottom = dirty_bottom;
}

int x70_osd_frame_row_dirty(int row)
{
    return row >= 0 && row < DIRTY_ROW_WORDS * 32 && (dirty_row_bits[row >> 5] >> (row & 31) & 1u);
}

void x70_osd_frame_end(void)
{
    frame_pixels = 0;
    frame_width = frame_stride = frame_height = frame_display = layout_width = layout_height = 0;
    window_left = window_top = window_right = window_bottom = windowed = 0;
}

/* Row `row` of the frame (inside the window), indexed by frame column minus window_left. */
static unsigned int *frame_row(int row)
{
    return frame_pixels + (unsigned int)(row - window_top) * frame_stride;
}

int x70_osd_frame_active(void) { return frame_pixels != 0; }
void *x70_osd_frame_pixels(void) { return frame_pixels; }
unsigned int x70_osd_frame_display(void) { return frame_display; }
unsigned int x70_osd_frame_width(void) { return frame_width; }
unsigned int x70_osd_frame_height(void) { return frame_height; }
unsigned int x70_osd_frame_stride_pixels(void) { return frame_stride; }
unsigned int x70_osd_frame_layout_width(void) { return layout_width; }
unsigned int x70_osd_frame_layout_height(void) { return layout_height; }

/* Layout to frame coordinates: the first frame column or row whose top-left corner lies at or after
 * layout coordinate v (exact for v >= 0; the frame is clipped at 0). Shapes that share an edge in the
 * layout share it in the frame. */
static int frame_x(int v) { return (v * (int)frame_width + (int)layout_width - 1) / (int)layout_width; }
static int frame_y(int v) { return (v * (int)frame_height + (int)layout_height - 1) / (int)layout_height; }

static unsigned int fill_rect(int x, int y, int width, int height, unsigned int argb, int under)
{
    if (!frame_pixels || width <= 0 || height <= 0 || (argb >> 24) == 0) return 0;
    int x1 = frame_x(x + width), y1 = frame_y(y + height);
    x = frame_x(x);
    y = frame_y(y);
    if (x < window_left) x = window_left;
    if (y < window_top) y = window_top;
    if (x1 > window_right) x1 = window_right;
    if (y1 > window_bottom) y1 = window_bottom;
    if (x >= x1 || y >= y1) return 0;
    /* An opaque source replaces the pixel: the same result as the blend, without reading the frame. */
    unsigned int opaque = (argb >> 24) == 255 && !under ? frame_from_argb(argb) : 0;
    /* What an underlay leaves on a transparent pixel. A pixel that holds it already was drawn by an earlier
     * fill, of this pass or of one before it: the X-T4 redraws into a surface stock does not clear, and
     * another blend would make the line more opaque each time. */
    unsigned int drawn = under ? blend_under(0, argb) : 0;
    mark_dirty(x, y, x1, y1);
    for (int row = y; row < y1; row++) {
        unsigned int *line = frame_row(row);
        if (opaque) {
            for (int column = x; column < x1; column++) line[column - window_left] = opaque;
            continue;
        }
        for (int column = x; column < x1; column++) {
            unsigned int *pixel = &line[column - window_left];
            if (!under) *pixel = x70_osd_blend(*pixel, argb);
            else if (*pixel != drawn) *pixel = blend_under(*pixel, argb);
        }
    }
    return (unsigned int)(x1 - x) * (unsigned int)(y1 - y);
}

unsigned int x70_osd_fill_rect(int x, int y, int width, int height, unsigned int argb)
{
    return fill_rect(x, y, width, height, argb, 0);
}

unsigned int x70_osd_fill_rect_under(int x, int y, int width, int height, unsigned int argb)
{
    return fill_rect(x, y, width, height, argb, 1);
}

/* Blends the layout-space image onto the frame, each frame pixel taking the image pixel under its
 * top-left corner (nearest neighbor; one to one while the layout is the frame). stock_order: the
 * image is in the frame's byte order, otherwise ARGB. */
static unsigned int blit(int x, int y, const unsigned int *pixels, unsigned int width, unsigned int height,
                         int stock_order)
{
    if (!frame_pixels || !pixels || !width || !height) return 0;
    int x0 = frame_x(x), y0 = frame_y(y);
    int x1 = frame_x(x + (int)width), y1 = frame_y(y + (int)height);
    if (x0 < window_left) x0 = window_left;
    if (y0 < window_top) y0 = window_top;
    if (x1 > window_right) x1 = window_right;
    if (y1 > window_bottom) y1 = window_bottom;
    if (x0 >= x1 || y0 >= y1) return 0;
    /* The layout column of frame column x0, as the quotient and remainder of x0 * layout / frame;
     * each next frame column adds layout / frame. */
    unsigned int first = (unsigned int)x0 * layout_width;
    int first_column = (int)(first / frame_width) - x;
    unsigned int first_rest = first % frame_width;
    mark_dirty(x0, y0, x1, y1);
    for (int row = y0; row < y1; row++) {
        unsigned int *line = frame_row(row);
        int source_row = (int)((unsigned int)row * layout_height / frame_height) - y;
        if (source_row < 0 || source_row >= (int)height) continue;
        const unsigned int *source = pixels + (unsigned int)source_row * width;
        int column = first_column;
        unsigned int rest = first_rest;
        for (int target = x0; target < x1; target++) {
            unsigned int pixel = (column >= 0 && column < (int)width) ? source[column] : 0;
            unsigned int *out = &line[target - window_left];
            if (stock_order) {
                /* The stock order is the frame order. Transparent pixels, most of an image, cost
                 * one test; opaque ones one store. */
                if ((pixel & 255) != 0)
                    *out = (pixel & 255) == 255 ? pixel : x70_osd_blend(*out, argb_from_frame(pixel));
            } else if (pixel != 0) {
                *out = x70_osd_blend(*out, pixel);
            }
            for (rest += layout_width; rest >= frame_width; rest -= frame_width) column++;
        }
    }
    return (unsigned int)(x1 - x0) * (unsigned int)(y1 - y0);
}

unsigned int x70_osd_blit(int x, int y, const unsigned int *pixels, unsigned int width, unsigned int height)
{
    return blit(x, y, pixels, width, height, 0);
}

unsigned int x70_osd_blit_stock_order(int x, int y, const unsigned int *pixels, unsigned int width, unsigned int height)
{
    return blit(x, y, pixels, width, height, 1);
}
