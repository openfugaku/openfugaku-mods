/* Pictures kept on top, through the image part and this one together,
 * against a model of what stock does
 *: one lock that hangs when
 * taken twice, which the create, the destroy and the composing take
 * themselves; a list per layer that a create appends to and the composing
 * draws from its head. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fm_stock_display_image.h"
#include "stock_display_xp5_image_target.generated.h"
#include "stock_display_xp5_image_order_target.generated.h"

void FM_StockDisplayXp5_imagesComposing(void);
uint32_t FM_StockDisplayXp5_imagesPlaced(void);

enum { NODES = 64, ORDER = 64 };

/* A node as far as the parts read one: the image handle at the located
 * offset, and the fields stock's node draw reads its place from, which the
 * create fills from the attributes as stock's does (place, image size,
 * shown size over image size, clip) at the offsets the order stub names. */
struct node {
    uint8_t unnamed_00[STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_HANDLE_OFFSET];
    uint32_t handle;
    int live, layer;
    const uint32_t *pixels;
    int row_bytes, width, height, uploads;
    float position[2];
    float image_size[3];
    float scale[2];
    int32_t clip[4];
};

_Static_assert(offsetof(struct node, position) == STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_POSITION,
               "position");
_Static_assert(offsetof(struct node, image_size) == STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_PIXELS,
               "image size");
_Static_assert(offsetof(struct node, scale) == STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_SCALE, "scale");
_Static_assert(offsetof(struct node, clip) == STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_CLIP, "clip");

static unsigned char seen[0x88];
static const uint32_t *seen_pixels;
static uint16_t seen_size[3];
static uint32_t seen_format, seen_flag, shows, destroys;
static void *answer, *shown, *destroyed;
volatile uint32_t check_busy, check_redraw, check_update_active;
volatile uint32_t check_open_count = 1;
/* Stock's update end never holds its semaphore in this check. */
int check_semaphore_take(uint32_t id, int32_t ticks) { (void)id; (void)ticks; return 0; }
int check_semaphore_give(uint32_t id) { (void)id; return 0; }
static int delays, delay_ticks, busy_for;

static struct node nodes[NODES];
static int refuse, locked, lock_twice, unlocked_work, flushes, flushed_with_redraw;
static uint32_t upload_format;
/* The layers' lists, as the nodes in drawing order. */
static struct node *order[ORDER];
static int ordered;

int check_lock(void)
{
    lock_twice += locked;
    locked = 1;
    return 0;
}

int check_unlock(void)
{
    unlocked_work += !locked;
    locked = 0;
    return 0;
}

int check_layer_add(uint32_t layer, void *node)
{
    unlocked_work += !locked;
    ((struct node *)node)->layer = (int)layer;
    order[ordered++] = node;
    return 0;
}

int check_layer_remove(void *node)
{
    int index;
    unlocked_work += !locked;
    for (index = 0; index < ordered && order[index] != node; ++index) {}
    if (index == ordered)
        return -255;
    for (--ordered; index < ordered; ++index)
        order[index] = order[index + 1];
    return 0;
}

void check_sub_data(uint32_t handle, const void *pixels, int32_t row_bytes, uint32_t format,
                    int32_t x, int32_t y, int32_t width, int32_t height)
{
    int index;
    unlocked_work += !locked;
    for (index = 0; index < NODES; ++index) {
        struct node *node = &nodes[index];
        if (!node->live || node->handle != handle)
            continue;
        node->pixels = pixels;
        node->row_bytes = row_bytes;
        node->width = width + x;
        node->height = height + y;
        ++node->uploads;
        upload_format = format;
    }
}

/* Stock's request: it composes when something asked for a redraw. */
int check_flush(void (*callback)(void))
{
    ++flushes;
    if (check_redraw && !callback) {
        ++flushed_with_redraw;
        FM_StockDisplayXp5_imagesComposing();
        check_unlock();
    }
    check_redraw = 0;
    return 0;
}

/* Stock's create takes the lock itself. */
void *check_create(const struct attributes *attributes, const uint32_t *pixels, const uint16_t *size,
                   uint32_t format, uint32_t flag)
{
    int index;
    memcpy(seen, attributes, sizeof seen);
    memcpy(seen_size, size, sizeof seen_size);
    seen_pixels = pixels;
    seen_format = format;
    seen_flag = flag;
    if (answer || refuse)
        return refuse ? 0 : answer;
    check_lock();
    for (index = 0; nodes[index].live; ++index) {}
    nodes[index] = (struct node){.handle = 0x100u + (uint32_t)index, .live = 1};
    {
        struct node *node = &nodes[index];
        float x, y;
        uint16_t shown[2];
        int16_t clip_at[2];
        uint16_t clip_size[2];
        memcpy(&x, seen, 4);
        memcpy(&y, seen + 4, 4);
        memcpy(shown, seen + 8, 4);
        memcpy(clip_at, seen + 0xc, 4);
        memcpy(clip_size, seen + 0x10, 4);
        node->position[0] = x;
        node->position[1] = y;
        node->image_size[0] = size[0];
        node->image_size[1] = size[1];
        node->image_size[2] = size[2];
        node->scale[0] = (float)shown[0] / size[0];
        node->scale[1] = (float)shown[1] / size[1];
        node->clip[0] = clip_at[0];
        node->clip[1] = clip_at[1];
        node->clip[2] = clip_size[0];
        node->clip[3] = clip_size[1];
    }
    check_layer_add(seen[0x14], &nodes[index]);
    check_unlock();
    return &nodes[index];
}

void check_show(void *node, uint32_t visible)
{
    shown = node;
    shows += visible;
    check_redraw = 1;
}

void check_destroy(void *node)
{
    destroyed = node;
    ++destroys;
    if ((struct node *)node >= nodes && (struct node *)node < nodes + NODES) {
        /* Stock frees only a node it finds in a list. */
        check_lock();
        if (!check_layer_remove(node))
            ((struct node *)node)->live = 0;
        check_unlock();
    }
    check_redraw = 1;
}

/* Stock's composing finishes while the caller sleeps. */
/* The output stock is set to; every output's frame is the canvas, so
 * places reach stock as given. */
static uint32_t output;

int check_property_get(uint32_t property, void *value)
{
    if (property != 6)
        return -30;
    *(uint32_t *)value = output;
    return 0;
}

/* With frames_known, outputs 1 and 2 have the frames of the rear screen
 * and the viewfinder, as stock gives them; every other output, and every
 * output without it, none. */
static int frames_known;
static unsigned int frame_asks;

void check_mode_size(uint32_t mode, uint32_t kind, uint32_t *width, uint32_t *height)
{
    float w = 0, h = 0;
    (void)kind;
    ++frame_asks;
    if (frames_known && mode == 1) {
        w = 720;
        h = 480;
    } else if (frames_known && mode == 2) {
        w = 1024;
        h = 768;
    } else if (frames_known && mode == 5) {
        /* A frame that is not whole pixels. */
        w = 960.5f;
        h = 544;
    }
    memcpy(width, &w, 4);
    memcpy(height, &h, 4);
}

int check_delay(uint32_t ticks)
{
    ++delays;
    delay_ticks += (int)ticks;
    if (delays == busy_for)
        check_busy = 0;
    return 0;
}

static int expect(const char *name, int condition)
{
    if (!condition)
        printf("%s\n", name);
    return condition;
}

/* A node stock creates for an item of its own. */
static struct node *stock_item(int layer)
{
    static struct node items[8];
    static int used;
    struct node *node = &items[used++];
    check_lock();
    check_layer_add((uint32_t)layer, node);
    check_unlock();
    return node;
}

static int compose(void)
{
    FM_StockDisplayXp5_imagesComposing();
    if (!locked)
        return 0;
    check_unlock();
    return 1;
}

static int update_and_order(void)
{
    static uint32_t pixels[8], other[8];
    const struct FM_StockDisplayImagePlace top = {.shown_width = 4, .shown_height = 2, .on_top = 1};
    const struct FM_StockDisplayImagePlace plain = {.shown_width = 4, .shown_height = 2};
    const struct FM_StockDisplayImagePlace lower = {.shown_width = 4, .shown_height = 2,
                                                    .layer = 3, .on_top = 1};
    struct node *first, *second, *unordered, *third, *item, *late;
    void *many[FM_STOCK_DISPLAY_IMAGES_ON_TOP];
    uint32_t composed;
    int ok = 1, index;

    first = FM_StockDisplay_imageCreate(pixels, 4, 2, &top);
    second = FM_StockDisplay_imageCreate(pixels, 4, 2, &top);
    unordered = FM_StockDisplay_imageCreate(pixels, 4, 2, &plain);
    third = FM_StockDisplay_imageCreate(pixels, 4, 2, &lower);
    ok &= expect("pictures are created", first && second && unordered && third && ordered == 4);

    /* In place: the node's own image, whole, with the caller's pixels. */
    check_redraw = 0;
    ok &= expect("an update is taken", FM_StockDisplay_imageUpdate(second, other, 4, 2) == 0);
    ok &= expect("the upload goes to the picture's image and to no other",
                 second->uploads == 1 && first->uploads == 0 && second->pixels == other);
    ok &= expect("rows of four bytes a pixel, the whole picture, as red green blue alpha",
                 second->row_bytes == 16 && second->width == 4 && second->height == 2 &&
                 upload_format == 1);
    ok &= expect("an update asks stock for a redraw", check_redraw == 1);
    ok &= expect("an update creates and destroys nothing", ordered == 4 && destroys == 1);
    ok &= expect("no picture, no update",
                 FM_StockDisplay_imageUpdate(0, other, 4, 2) == -1 &&
                 FM_StockDisplay_imageUpdate(second, 0, 4, 2) == -1);
    second->handle = 0;
    check_redraw = 0;
    ok &= expect("a picture without an image is not updated",
                 FM_StockDisplay_imageUpdate(second, other, 4, 2) == -1 && second->uploads == 1 &&
                 check_redraw == 0);
    second->handle = 0x777;
    ok &= expect("the lock is never taken twice and is released", !lock_twice && !locked);
    ok &= expect("stock's lists and images are only touched under the lock", !unlocked_work);

    /* Stock creates items after the page; each composition draws the
     * pictures on top after them, in their own order, and leaves every
     * other node where it was. */
    item = stock_item(0);
    late = stock_item(3);
    composed = FM_StockDisplay_imagesComposed();
    ok &= expect("the composing holds the lock when the part returns", compose());
    ok &= expect("compositions are counted", FM_StockDisplay_imagesComposed() == composed + 1);
    ok &= expect("pictures on top are drawn last of their layer, in creation order",
                 ordered == 6 && order[0] == unordered && order[1] == item && order[2] == late &&
                 order[3] == first && order[4] == second && order[5] == third);
    ok &= expect("a picture stays on its layer", first->layer == 0 && third->layer == 3);
    compose();
    ok &= expect("a second composition changes nothing",
                 order[0] == unordered && order[3] == first && order[4] == second &&
                 order[5] == third);

    /* A destroyed picture is no longer ordered; the others keep their order. */
    FM_StockDisplay_imageDestroy(first);
    ok &= expect("the destroyed picture is off the list", ordered == 5 && !first->live);
    late = stock_item(0);
    compose();
    ok &= expect("the pictures left are still drawn last",
                 ordered == 6 && order[3] == late && order[4] == second && order[5] == third);
    FM_StockDisplay_imageDestroy(unordered);
    FM_StockDisplay_imageDestroy(second);
    FM_StockDisplay_imageDestroy(third);
    compose();
    ok &= expect("with no picture on top a composition moves nothing", ordered == 3);

    /* The bound. */
    for (index = 0; index < FM_STOCK_DISPLAY_IMAGES_ON_TOP; ++index)
        many[index] = FM_StockDisplay_imageCreate(pixels, 4, 2, &top);
    ok &= expect("as many pictures on top as the header says",
                 many[FM_STOCK_DISPLAY_IMAGES_ON_TOP - 1] != 0);
    shows = 0;
    ok &= expect("one more is refused, never shown, and leaves nothing with stock",
                 FM_StockDisplay_imageCreate(pixels, 4, 2, &top) == 0 && shows == 0 &&
                 ordered == 3 + FM_STOCK_DISPLAY_IMAGES_ON_TOP);
    ok &= expect("a picture not on top is still created",
                 (unordered = FM_StockDisplay_imageCreate(pixels, 4, 2, &plain)) != 0);
    FM_StockDisplay_imageDestroy(unordered);
    FM_StockDisplay_imageDestroy(many[0]);
    ok &= expect("room again after a destroy",
                 (many[0] = FM_StockDisplay_imageCreate(pixels, 4, 2, &top)) != 0);
    compose();
    ok &= expect("the newest picture on top is the last drawn", order[ordered - 1] == many[0]);
    for (index = 0; index < FM_STOCK_DISPLAY_IMAGES_ON_TOP; ++index)
        FM_StockDisplay_imageDestroy(many[index]);
    ok &= expect("nothing left", ordered == 3);

    /* Stock changes to another output and composes before the pictures'
     * owner has run: the pictures made for the old output are not drawn,
     * stock's own items are, and nothing else moves. */
    first = FM_StockDisplay_imageCreate(pixels, 4, 2, &top);
    second = FM_StockDisplay_imageCreate(pixels, 4, 2, &lower);
    compose();
    ok &= expect("pictures for stock's output are drawn", ordered == 5 && order[4] == second);
    output = 2;
    compose();
    ok &= expect("pictures for another output are not drawn",
                 ordered == 3 && first->live && second->live);
    compose();
    ok &= expect("and stay so while the output is another", ordered == 3);
    /* A picture created now is for the new output. */
    third = FM_StockDisplay_imageCreate(pixels, 4, 2, &top);
    compose();
    ok &= expect("a picture made for the new output is drawn, the old ones still not",
                 ordered == 4 && order[3] == third);
    /* The old pictures are destroyed by their owner: stock finds and frees them. */
    FM_StockDisplay_imageDestroy(first);
    ok &= expect("a picture kept from the screen is freed by its destroy",
                 !first->live && ordered == 4);
    /* Back on the first output before the owner ran: its picture is drawn
     * again, in its place after stock's items, and the other one is not. */
    output = 0;
    compose();
    ok &= expect("a picture is drawn again when stock returns to its output",
                 ordered == 4 && order[3] == second && second->layer == 3 && third->live);
    output = 2;
    compose();
    ok &= expect("and the other way around", ordered == 4 && order[3] == third);
    FM_StockDisplay_imageDestroy(second);
    FM_StockDisplay_imageDestroy(third);
    output = 0;
    compose();
    ok &= expect("nothing left after the outputs", ordered == 3 && !second->live && !third->live);
    ok &= expect("the lock stayed balanced", !lock_twice && !locked && !unlocked_work);

    /* The request. */
    flushes = 0;
    check_redraw = 0;
    check_update_active = 1;
    ok &= expect("inside a display update the asking is left to its end",
                 FM_StockDisplay_imagesCompose() == 0 && flushes == 0 && check_redraw == 1);
    check_update_active = 0;
    check_redraw = 0;
    composed = FM_StockDisplay_imagesComposed();
    ok &= expect("outside one stock is asked", FM_StockDisplay_imagesCompose() == 1 && flushes == 1);
    ok &= expect("and composes although nothing of stock's changed",
                 flushed_with_redraw == 1 && FM_StockDisplay_imagesComposed() == composed + 1);
    ok &= expect("the lock was balanced throughout", !lock_twice && !locked && !unlocked_work);
    return ok;
}

/* Where stock's node draw puts a node now: its place, and its image size
 * times its scale, each edge to the nearest pixel, and its clip. */
struct drawn {
    int left, top, right, bottom;
    int32_t clip[4];
};

static struct drawn drawn(const struct node *node)
{
    const float right = node->position[0] + node->image_size[0] * node->scale[0];
    const float bottom = node->position[1] + node->image_size[1] * node->scale[1];
    struct drawn out = {
        (int)(node->position[0] + 0.5f), (int)(node->position[1] + 0.5f),
        (int)(right + 0.5f), (int)(bottom + 0.5f), {0},
    };
    memcpy(out.clip, node->clip, sizeof out.clip);
    return out;
}

static int in_order(const struct node *node)
{
    for (int index = 0; index < ordered; ++index)
        if (order[index] == node)
            return 1;
    return 0;
}

/* The strips of a page on the canvas of the output set now, as the frames
 * part makes them: full width, a tenth of the canvas's rows each (the
 * stub's canvas has 400 rows on every output). */
static int page(struct node **strips, int count)
{
    static uint32_t pixels[1024 * 48];
    uint16_t width, height;
    int rows;
    FM_StockDisplay_imageCanvas(&width, &height);
    rows = height / count;
    for (int index = 0; index < count; ++index) {
        const struct FM_StockDisplayImagePlace place = {
            .top = (int16_t)(index * rows), .shown_width = width, .shown_height = (uint16_t)rows,
            .on_top = 1,
        };
        strips[index] = FM_StockDisplay_imageCreate(pixels, width, (uint16_t)rows, &place);
        if (!strips[index])
            return 0;
    }
    return 1;
}

/* Every strip drawn, inside its clip and the clip the whole draw, the
 * strips one under the other with no gap and no overlap from the top of
 * the frame to its bottom, each the frame's width. */
static int tiles(struct node **strips, int count, int frame_width, int frame_height)
{
    int ok = 1, bottom = 0;
    for (int index = 0; index < count; ++index) {
        const struct drawn at = drawn(strips[index]);
        ok &= in_order(strips[index]);
        ok &= at.left == 0 && at.right == frame_width && at.top == bottom;
        ok &= at.clip[0] == at.left && at.clip[1] == at.top && at.clip[2] == at.right - at.left &&
              at.clip[3] == at.bottom - at.top;
        bottom = at.bottom;
    }
    return ok && bottom == frame_height;
}

static int other_output(void)
{
    struct node *strips[10], *finder[10];
    struct node saved[10];
    uint32_t placed;
    int ok = 1, index;

    /* The page on the rear screen: ten strips on 720 by 480. */
    frames_known = 1;
    output = 1;
    ok &= expect("a page on the rear screen", page(strips, 10));
    compose();
    ok &= expect("drawn where it was made", tiles(strips, 10, 720, 480));
    for (index = 0; index < 10; ++index)
        saved[index] = *strips[index];

    /* The eye at the viewfinder: stock composes for 1024 by 768 before the
     * page's owner has run. Each strip is drawn, scaled from its frame to
     * the new one edge by edge, so the page fills the viewfinder. */
    placed = FM_StockDisplayXp5_imagesPlaced();
    output = 2;
    compose();
    ok &= expect("the old page fills the new frame, strip under strip", tiles(strips, 10, 1024, 768));
    ok &= expect("its scale is the frames' ratio, to the nearest single-precision number",
                 strips[0]->scale[0] == 1024.0f / 600.0f && strips[0]->scale[1] == 77.0f / 40.0f &&
                 strips[1]->scale[1] == 77.0f / 40.0f && strips[2]->scale[1] == 76.0f / 40.0f);
    ok &= expect("each strip placed once", FM_StockDisplayXp5_imagesPlaced() == placed + 10);
    ok &= expect("a strip of 48 rows of 480 is 77 rows of 768, the next ends at 154",
                 drawn(strips[0]).bottom == 77 && drawn(strips[1]).bottom == 154);
    frame_asks = 0;
    compose();
    ok &= expect("placed once, not at every composition",
                 FM_StockDisplayXp5_imagesPlaced() == placed + 10 && frame_asks == 0 &&
                 tiles(strips, 10, 1024, 768));

    /* The owner makes the page again for the viewfinder's canvas (533 by
     * 400 with the stub's 400 rows), each new strip before the old one
     * goes: at every composition between, every row of the frame is drawn. */
    {
        uint16_t width, height;
        FM_StockDisplay_imageCanvas(&width, &height);
        ok &= expect("the viewfinder's canvas", width == 533 && height == 400);
    }
    for (index = 0; index < 10; ++index) {
        static uint32_t pixels[533 * 40];
        const struct FM_StockDisplayImagePlace place = {
            .top = (int16_t)(index * 40), .shown_width = 533, .shown_height = 40, .on_top = 1,
        };
        finder[index] = FM_StockDisplay_imageCreate(pixels, 533, 40, &place);
        FM_StockDisplay_imageDestroy(strips[index]);
        compose();
        {
            struct node *now[10];
            for (int strip = 0; strip < 10; ++strip)
                now[strip] = strip <= index ? finder[strip] : strips[strip];
            ok &= expect("between the replacements the frame is covered", tiles(now, 10, 1024, 768));
        }
    }
    ok &= expect("the new page is drawn as made", tiles(finder, 10, 1024, 768));
    for (index = 0; index < 10; ++index)
        saved[index] = *finder[index];
    ok &= expect("only the new pictures are left", ordered == 3 + 10);

    /* Back to the rear screen before the owner runs: the viewfinder's
     * strips are drawn at 720 by 480; and back again, as made. */
    output = 1;
    compose();
    ok &= expect("the viewfinder's page fills the rear screen", tiles(finder, 10, 720, 480));
    placed = FM_StockDisplayXp5_imagesPlaced();
    output = 2;
    compose();
    ok &= expect("on its own output a picture is drawn as made", tiles(finder, 10, 1024, 768));
    ok &= expect("back on its own output is no placement for another",
                 FM_StockDisplayXp5_imagesPlaced() == placed);
    for (index = 0; index < 10; ++index)
        ok &= expect("its own fields again, exactly",
                     !memcmp(finder[index]->position, saved[index].position, sizeof saved[index].position) &&
                     !memcmp(finder[index]->scale, saved[index].scale, sizeof saved[index].scale) &&
                     !memcmp(finder[index]->clip, saved[index].clip, sizeof saved[index].clip));
    ok &= expect("the viewfinder's strip 3 at row 230, 77 rows high",
                 finder[3]->position[1] == 230.0f && finder[3]->clip[3] == 77);
    for (index = 0; index < 10; ++index)
        FM_StockDisplay_imageDestroy(finder[index]);

    /* A rear screen page, out and back: its fields are its own again. */
    output = 1;
    ok &= expect("a page on the rear screen again", page(strips, 10));
    for (index = 0; index < 10; ++index)
        saved[index] = *strips[index];
    output = 2;
    compose();
    output = 1;
    compose();
    for (index = 0; index < 10; ++index)
        ok &= expect("out and back leaves the fields as created",
                     !memcmp(strips[index]->position, saved[index].position, sizeof saved[index].position) &&
                     !memcmp(strips[index]->scale, saved[index].scale, sizeof saved[index].scale) &&
                     !memcmp(strips[index]->clip, saved[index].clip, sizeof saved[index].clip));

    /* An output whose frame stock does not give in whole pixels: the old
     * pictures are kept off the screen, as before, and drawn again on
     * their own output. */
    output = 5;
    compose();
    for (index = 0; index < 10; ++index)
        ok &= expect("not drawn on an output without a whole frame", !in_order(strips[index]));
    output = 7;
    compose();
    ok &= expect("nor on one without a frame", !in_order(strips[0]));
    output = 1;
    compose();
    ok &= expect("drawn again on its own", tiles(strips, 10, 720, 480));
    for (index = 0; index < 10; ++index)
        FM_StockDisplay_imageDestroy(strips[index]);

    /* A page made on an output without a frame is not placed for one
     * with a frame: there is nothing to scale from. */
    output = 7;
    ok &= expect("a page on an output without a frame", page(strips, 10));
    output = 1;
    compose();
    ok &= expect("not drawn on another output", !in_order(strips[0]) && !in_order(strips[9]));
    output = 7;
    compose();
    ok &= expect("drawn on its own", in_order(strips[0]) && in_order(strips[9]));
    for (index = 0; index < 10; ++index)
        FM_StockDisplay_imageDestroy(strips[index]);

    /* Fifty changes with a page that the owner makes again after each: no
     * node is left over and none is kept twice. */
    for (int change = 0; change < 50; ++change) {
        struct node *made[10];
        output = 1 + (change & 1);
        ok &= expect("a page", page(made, 10));
        output = 2 - (change & 1);
        compose();
        ok &= expect("the page fills the next frame",
                     tiles(made, 10, output == 2 ? 1024 : 720, output == 2 ? 768 : 480));
        for (index = 0; index < 10; ++index)
            FM_StockDisplay_imageDestroy(made[index]);
    }
    ok &= expect("nothing left after fifty changes", ordered == 3);
    {
        int live = 0;
        for (index = 0; index < NODES; ++index)
            live += nodes[index].live;
        ok &= expect("no node of the parts alive", live == 0);
    }
    frames_known = 0;
    output = 0;
    ok &= expect("the lock balanced through the changes", !lock_twice && !locked && !unlocked_work);
    return ok;
}

int main(void)
{
    static uint32_t pixels[4];
    const struct FM_StockDisplayImagePlace top = {.shown_width = 2, .shown_height = 2, .on_top = 1};
    int ok = 1;

    /* Stock refuses the picture: nothing is kept. */
    refuse = 1;
    ok &= expect("a refused picture on top is not kept",
                 FM_StockDisplay_imageCreate(pixels, 2, 2, &top) == 0);
    FM_StockDisplayXp5_imagesComposing();
    check_unlock();
    ok &= expect("and a composition orders nothing", ordered == 0 && !lock_twice);
    refuse = 0;
    destroys = 1; /* update_and_order counts from one destroy */
    ok &= update_and_order();
    ok &= other_output();
    return ok ? 0 : 1;
}
