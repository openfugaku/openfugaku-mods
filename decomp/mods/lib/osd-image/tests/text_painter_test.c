#include <assert.h>
#include <stddef.h>

#include "x70_osd_image.h"

struct image_call {
    void *context;
    int x, y;
    const void *pixels;
    unsigned int width, height, stride;
};

struct recorder {
    struct image_call calls[8];
    unsigned int count;
};

static struct recorder painter_calls, native_calls;
static const unsigned char asset_pixels[11 * 9 * 4];
static const unsigned char sheet_pixels[32 * 8 * 4];
static const struct x70mod_glyph glyphs[] = {
    {'A', 3, 5, 0, 2, 0},
    {'B', 4, 6, 0, 9, 0},
};
static const struct x70mod_image asset = {asset_pixels, 11, 9, 13, 0};
static const struct x70mod_image sheet = {sheet_pixels, 32, 8, 11, 0};

static void record_image(struct recorder *recorder, void *context, int x, int y,
                         const void *pixels, unsigned int width, unsigned int height,
                         unsigned int stride)
{
    struct image_call *call;
    assert(recorder->count < 8);
    call = &recorder->calls[recorder->count++];
    call->context = context;
    call->x = x;
    call->y = y;
    call->pixels = pixels;
    call->width = width;
    call->height = height;
    call->stride = stride;
}

static void painter_image(void *context, int x, int y, const void *pixels,
                          unsigned int width, unsigned int height, unsigned int stride)
{
    record_image((struct recorder *)context, context, x, y, pixels, width, height, stride);
}

void x70_osd_image(int x, int y, const void *pixels, unsigned int width,
                   unsigned int height, unsigned int stride)
{
    record_image(&native_calls, 0, x, y, pixels, width, height, stride);
}

static void reset(void)
{
    painter_calls.count = 0;
    native_calls.count = 0;
}

static int matches(const struct image_call *call, void *context, int x, int y,
                   const void *pixels, unsigned int width, unsigned int height,
                   unsigned int stride)
{
    return call->context == context && call->x == x && call->y == y &&
        call->pixels == pixels && call->width == width && call->height == height &&
        call->stride == stride;
}

static void same_draws(const struct recorder *left, const struct recorder *right)
{
    unsigned int i;
    assert(left->count == right->count);
    for (i = 0; i < left->count; ++i) {
        assert(left->calls[i].x == right->calls[i].x);
        assert(left->calls[i].y == right->calls[i].y);
        assert(left->calls[i].pixels == right->calls[i].pixels);
        assert(left->calls[i].width == right->calls[i].width);
        assert(left->calls[i].height == right->calls[i].height);
        assert(left->calls[i].stride == right->calls[i].stride);
    }
}

int main(void)
{
    const struct x70_osd_painter painter = {painter_image, &painter_calls};
    const struct x70_osd_painter no_callback = {0, &painter_calls};
    struct recorder expected_text;

    reset();
    x70_osd_paint_asset(&painter, 10, 20, &asset, 0, 0);
    assert(painter_calls.count == 1 && native_calls.count == 0);
    assert(matches(&painter_calls.calls[0], &painter_calls, 10, 20, asset_pixels, 11, 9, 13));

    reset();
    x70_osd_asset(10, 20, &asset, 0, 0);
    assert(native_calls.count == 1 && painter_calls.count == 0);
    assert(matches(&native_calls.calls[0], 0, 10, 20, asset_pixels, 11, 9, 13));

    reset();
    x70_osd_paint_asset(&painter, 14, 23, &asset, 6, 5);
    assert(painter_calls.count == 1);
    assert(matches(&painter_calls.calls[0], &painter_calls, 14, 23, asset_pixels, 6, 5, 13));

    reset();
    x70_osd_paint_text(&painter, 100, 200, &sheet, glyphs, 2, "A?B");
    assert(painter_calls.count == 2 && native_calls.count == 0);
    assert(matches(&painter_calls.calls[0], &painter_calls, 100, 200, sheet_pixels + 4 * 2, 3, 8, 11));
    assert(matches(&painter_calls.calls[1], &painter_calls, 105, 200, sheet_pixels + 4 * 9, 4, 8, 11));
    expected_text = painter_calls;

    reset();
    x70_osd_text(100, 200, &sheet, glyphs, 2, "A?B");
    assert(native_calls.count == 2 && painter_calls.count == 0);
    same_draws(&expected_text, &native_calls);

    reset();
    x70_osd_paint_asset(0, 10, 20, &asset, 0, 0);
    x70_osd_paint_text(0, 100, 200, &sheet, glyphs, 2, "AB");
    x70_osd_paint_asset(&no_callback, 10, 20, &asset, 0, 0);
    x70_osd_paint_text(&no_callback, 100, 200, &sheet, glyphs, 2, "AB");
    assert(painter_calls.count == 0 && native_calls.count == 0);
    return 0;
}
