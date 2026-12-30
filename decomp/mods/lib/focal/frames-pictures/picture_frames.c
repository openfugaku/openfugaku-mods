#include "focal_picture_frames.h"

#include "fm_gl_display.h"
#include "fm_stock_display_image.h"
#include "focal_layer_gl_occlusion.h"

static uint32_t now(const struct Focal_PictureFrames *frames)
{
    return frames->clock ? frames->clock() : 0;
}

/* The drawer's bytes are red, green, blue, alpha in memory order; a stock
 * picture's pixel is a word with red in its high byte. */
static int paint(void *context, uint32_t *pixels, int first_row, int rows)
{
    static const unsigned char opaque[4] = {0, 0, 0, 255};
    struct Focal_PictureFrames *frames = context;
    const int width = frames->strips.width, height = frames->strips.height;
    const struct FM_GLDamage strip = {
        .left = 0, .top = first_row, .right = width, .bottom = first_row + rows,
    };
    /* A strip the batch covers with opaque drawing is painted over an
     * opaque ground, which spares the drawer its conversion to straight
     * alpha; any other keeps its transparency for stock to blend. */
    const int covered = Focal_LayerGL_coversDamage(frames->batch, width, height, &strip);
    const uint32_t start = now(frames);
    const int result = Focal_Software_drawRows(frames->batch, frames->glyphs, frames->vectors,
                                               frames->vector_pixels, (unsigned char *)pixels,
                                               width, first_row, rows, covered ? opaque : 0);
    int index;
    if (result)
        return result;
    for (index = 0; index < width * rows; ++index)
        pixels[index] = __builtin_bswap32(pixels[index]);
    frames->stats.translucent += !covered;
    frames->stats.paint_time += now(frames) - start;
    return 0;
}

/* The entry of `picture` among the pictures of an earlier display, or -1. */
static int retired_index(const struct Focal_PictureFrames *frames, const void *picture)
{
    int index;
    for (index = 0; picture && index < frames->retired_count; ++index)
        if (frames->retired[index] == picture)
            return index;
    return -1;
}

/* Forget `picture` as one of an earlier display; nonzero when it was. */
static int unretire(struct Focal_PictureFrames *frames, const void *picture)
{
    const int index = retired_index(frames, picture);
    if (index < 0)
        return 0;
    frames->retired[index] = frames->retired[--frames->retired_count];
    frames->retired[frames->retired_count] = 0;
    return 1;
}

/* Destroy every picture of an earlier display still held. */
static void drop_retired(struct Focal_PictureFrames *frames)
{
    while (frames->retired_count) {
        void *picture = frames->retired[--frames->retired_count];
        frames->retired[frames->retired_count] = 0;
        FM_StockDisplay_imageDestroy(picture);
        ++frames->stats.destroyed;
    }
}

static void *put(void *context, void *picture, const uint32_t *pixels, int first_row, int rows)
{
    struct Focal_PictureFrames *frames = context;
    const uint32_t start = now(frames);
    /* A picture of the display before is of another size and place: it is
     * replaced, never given these pixels. */
    void *shown = unretire(frames, picture)
        ? Focal_PictureFrames_replace(frames, picture, pixels, first_row, rows)
        : Focal_PictureFrames_put(frames, picture, pixels, first_row, rows);
    frames->stats.put_time += now(frames) - start;
    if (shown && shown == picture) {
        ++frames->stats.updated;
    } else {
        frames->stats.created += shown != 0;
        frames->stats.destroyed += picture != 0;
    }
    return shown;
}

static void drop(void *context, void *picture)
{
    struct Focal_PictureFrames *frames = context;
    (void)unretire(frames, picture);
    FM_StockDisplay_imageDestroy(picture);
    ++frames->stats.destroyed;
}

static int ready(void *context)
{
    struct Focal_PictureFrames *frames = context;
    const uint32_t start = now(frames);
    const int settled = FM_StockDisplay_imagesSettle();
    frames->stats.settle_time = now(frames) - start;
    if (frames->stats.settle_time > frames->stats.longest_settle)
        frames->stats.longest_settle = frames->stats.settle_time;
    return settled;
}

/* Strips for the canvas of the display stock draws now. */
static int bind(struct Focal_PictureFrames *frames, uint32_t *pixels, uint32_t pixel_capacity,
                int wanted_rows)
{
    const struct Focal_PictureStripsHost host = {frames, paint, put, drop, ready};
    uint16_t width = 0, height = 0;
    int rows;
    frames->output = FM_StockDisplay_imageOutput();
    FM_StockDisplay_imageCanvas(&width, &height);
    rows = Focal_PictureStrips_rows(width, height, wanted_rows, pixel_capacity);
    if (!rows)
        return -1;
    frames->batch = 0;
    frames->glyphs = 0;
    frames->vectors = 0;
    frames->vector_pixels = 0;
    return Focal_PictureStrips_init(&frames->strips, &host, pixels, width, height, rows);
}

int Focal_PictureFrames_init(struct Focal_PictureFrames *frames, uint32_t *pixels,
                             uint32_t pixel_capacity, int wanted_rows, int layer)
{
    if (layer < 0 || layer > UINT8_MAX)
        return -1;
    frames->layer = (uint8_t)layer;
    frames->replace = 0;
    frames->stats = (struct Focal_PictureFramesStats){0};
    frames->retired_count = 0;
    for (int index = 0; index < FOCAL_PICTURE_STRIPS_MAX; ++index)
        frames->retired[index] = 0;
    return bind(frames, pixels, pixel_capacity, wanted_rows);
}

int Focal_PictureFrames_displayChanged(const struct Focal_PictureFrames *frames)
{
    return FM_StockDisplay_imageOutput() != frames->output;
}

int Focal_PictureFrames_follow(struct Focal_PictureFrames *frames, uint32_t *pixels,
                               uint32_t pixel_capacity, int wanted_rows)
{
    const int width = frames->strips.width, height = frames->strips.height;
    const int shown = frames->strips.shown, count = frames->strips.count;
    void *old[FOCAL_PICTURE_STRIPS_MAX];
    int index;
    /* The old strips' pictures stay on the screen as pictures of an
     * earlier display; the strips' own counts start again with the new
     * strips. */
    for (index = 0; index < count; ++index) {
        old[index] = frames->strips.pictures[index];
        if (!old[index] || retired_index(frames, old[index]) >= 0)
            continue;
        if (frames->retired_count < FOCAL_PICTURE_STRIPS_MAX) {
            frames->retired[frames->retired_count++] = old[index];
        } else {
            FM_StockDisplay_imageDestroy(old[index]);
            ++frames->stats.destroyed;
            old[index] = 0;
        }
    }
    if (bind(frames, pixels, pixel_capacity, wanted_rows)) {
        drop_retired(frames);
        frames->strips.count = 0;
        frames->strips.shown = 0;
        return -1;
    }
    /* Each new strip takes the old picture of its index, which its first
     * put replaces; until then stock shows that one in its rows. */
    for (index = 0; index < count && index < frames->strips.count; ++index)
        frames->strips.pictures[index] = old[index];
    if (shown)
        Focal_PictureStrips_show(&frames->strips);
    return frames->strips.width != width || frames->strips.height != height;
}

int Focal_PictureFrames_width(const struct Focal_PictureFrames *frames)
{
    return frames->strips.width;
}

int Focal_PictureFrames_height(const struct Focal_PictureFrames *frames)
{
    return frames->strips.height;
}

int Focal_PictureFrames_draw(struct Focal_PictureFrames *frames, struct Focal_LayerTree *tree,
                             const struct Focal_LayerGL *batch, const struct x70_glyphs *glyphs,
                             const struct x70_vector_atlases *vectors,
                             Focal_VectorPixels vector_pixels)
{
    struct FM_Rect rectangles[FM_GL_DAMAGE_RECTS];
    const int width = frames->strips.width, height = frames->strips.height;
    const unsigned int count =
        Focal_LayerTree_damage(tree, width, height, rectangles, 0, FM_GL_DAMAGE_RECTS);
    const uint32_t presents = frames->strips.stats.presents;
    const struct Focal_PictureFramesStats before = frames->stats;
    unsigned int index;
    int left;
    /* Pictures for another display than stock draws now would be placed
     * and sized wrongly: the frame waits for Focal_PictureFrames_follow. */
    if (Focal_PictureFrames_displayChanged(frames))
        return frames->strips.shown ? frames->strips.count : 0;
    for (index = 0; index < count; ++index)
        Focal_PictureStrips_damage(&frames->strips, rectangles[index]);
    /* The strips hold the damage from here on, hidden or shown. */
    Focal_LayerTree_drawn(tree, width, height);
    frames->stats.rectangles = count;
    frames->batch = batch;
    frames->glyphs = glyphs;
    frames->vectors = vectors;
    frames->vector_pixels = vector_pixels;
    frames->stats.paint_time = 0;
    frames->stats.put_time = 0;
    left = Focal_PictureStrips_present(&frames->strips);
    /* Every strip is put: the pictures of the display before that no
     * strip took are covered now. */
    if (frames->retired_count && !frames->strips.damaged)
        drop_retired(frames);
    if (frames->strips.stats.presents != presents) {
        ++frames->stats.frames;
    } else {
        frames->stats.paint_time = before.paint_time;
        frames->stats.put_time = before.put_time;
    }
    return left;
}

void Focal_PictureFrames_show(struct Focal_PictureFrames *frames)
{
    Focal_PictureStrips_show(&frames->strips);
}

void Focal_PictureFrames_hide(struct Focal_PictureFrames *frames)
{
    Focal_PictureStrips_hide(&frames->strips);
    drop_retired(frames);
}

int Focal_PictureFrames_shown(const struct Focal_PictureFrames *frames)
{
    return frames->strips.shown;
}

void Focal_PictureFrames_invalidate(struct Focal_PictureFrames *frames)
{
    Focal_PictureStrips_damageAll(&frames->strips);
}

int Focal_PictureFrames_pending(const struct Focal_PictureFrames *frames)
{
    return __builtin_popcount(frames->strips.damaged);
}
