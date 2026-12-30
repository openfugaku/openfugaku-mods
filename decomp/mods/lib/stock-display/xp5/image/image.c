/* FM_StockDisplay_imageCreate and FM_StockDisplay_imageDestroy for the
 * X-Processor 5 display task.
 *
 * STOCK_IMAGE_CREATE(attributes, pixels, size, format, flag) takes the
 * display task's lock, allocates a node, creates an image of the stock
 * vector graphics library from the caller's pixels and uploads them once;
 * any format but 2 takes the pixels as they are. STOCK_IMAGE_SHOW(node, 1)
 * and STOCK_IMAGE_DESTROY(node) are the UI library's wrappers, which also
 * ask for a redraw. The UI library asks for a composition of the nodes
 * after a display update when that redraw word is set: it first sleeps
 * STOCK_TASK_DELAY(3) at a time while the word at STOCK_COMPOSE_BUSY_WORD
 * is 1, sets it to 1, and the composing task's completion callback clears
 * it. The attributes are the 0x88-byte block stock fills for
 * its own nodes; the fields named here are the ones the create applies, and
 * its numbers are written as bit patterns because this file uses no
 * floating-point register.
 *
 * A node keeps the handle of its image (a 32-bit word at
 * STOCK_IMAGE_HANDLE_OFFSET), and the create uploads the pixels with the
 * vector graphics library's image upload, STOCK_VG_IMAGE_SUB_DATA(handle,
 * pixels, bytes per row, format, x, y, width, height), under the task's
 * lock (STOCK_IMAGE_LOCK, STOCK_IMAGE_UNLOCK). The update here is that same
 * call for a node that exists. The lock is one kernel object and not
 * recursive: it is never held across another stock call that takes it.
 *
 * A picture that asks to stay on top of its layer is handed to the part
 * image/order, which a build that shows such pictures links; a build
 * without it refuses them.
 *
 * The UI library's STOCK_COMPOSE_FLUSH(callback) is what asks for a
 * composition: it waits for the busy word, and if the word at
 * STOCK_REDRAW_WORD is set it posts the request and clears the word. Stock
 * calls it at the end of a display update, during which the word at
 * STOCK_UPDATE_ACTIVE_WORD is nonzero.
 *
 * The display task composes for one output at a time (rear screen,
 * viewfinder, external output). Which one is a number its client sets as
 * one of the task's properties; the task takes the number over when it is
 * asked to compose and changes its output at the start of that
 * composition. STOCK_DISPLAY_PROPERTY_GET(STOCK_DISPLAY_OUTPUT_PROPERTY,
 * &mode) reads the number as set, which is the output of the next
 * composition, and STOCK_DISPLAY_MODE_SIZE(mode, 0, &width, &height) gives
 * an output's frame in pixels as single-precision numbers; an image
 * node's own draw asks the latter on every composition. Node places are in
 * those pixels: the UI library scales its items from the units a screen
 * is designed in (480 rows on every output, 720 columns on the rear screen
 * and 640 in the viewfinder) before it hands them over. The canvas given
 * here is the same: STOCK_IMAGE_CANVAS_HEIGHT rows on every output, and as
 * many columns as keep its units square on the frame; a place is scaled to
 * the frame here, each edge rounded to the nearest pixel as the UI library
 * rounds. STOCK_IMAGE_CANVAS_WIDTH is the canvas of an output whose frame
 * stock does not tell.
 *
 * Stock's end of a display update runs on the UI library's task, not on
 * the UI task: it takes a semaphore of its own (STOCK_UPDATE_END_SEMAPHORE,
 * through STOCK_SEMAPHORE_TAKE(id, ticks) and STOCK_SEMAPHORE_GIVE(id); a
 * take with no ticks answers at once, 0 when it got it), waits for the
 * busy word item by item, calls STOCK_COMPOSE_FLUSH and gives the
 * semaphore back. A flush called from the UI task takes no semaphore, so a
 * caller that asks back to back sets the busy word again before the other
 * task's wait (a look every STOCK_TASK_DELAY(3)) has seen it clear: that
 * task then waits for as long as the caller goes on, holding its
 * semaphore, and with it everything stock does after a display update (a
 * change of output, the steps of a power off). The request for such a
 * caller therefore takes the semaphore without waiting and asks only with
 * the busy word clear. That alone is not enough: stock waits for the busy
 * word in three more places that take no semaphore, each asleep between
 * two looks, and the UI task, woken at the same tick, would set the word
 * again before the look. The part image/waits counts those sleeps, and the
 * request does not ask while one may be going on
 * (FM_StockDisplayXp5_stockWaits); without that part it never asks.
 * Stock's display library counts its users in the word at
 * STOCK_DISPLAY_OPEN_COUNT; its end (reached when the camera switches
 * off) takes the count to 0 before it destroys the nodes and the
 * composing task's objects, and nothing may ask after that. */
#include <stddef.h>
#include "../../include/fm_stock_display_image.h"
#include "stock_display_xp5_image_target.generated.h"

struct attributes {
    uint32_t x, y;                      /* +0x00: single-precision numbers */
    uint16_t shown_width, shown_height; /* +0x08 */
    int16_t clip_x, clip_y;             /* +0x0c */
    uint16_t clip_width, clip_height;   /* +0x10 */
    uint8_t layer;                      /* +0x14 */
    uint8_t clip_enable;                /* +0x15 */
    uint8_t transform_mode;             /* +0x16 */
    uint8_t alpha_mode;                 /* +0x17 */
    uint8_t unnamed_18[0x20];
    uint32_t key;                       /* +0x38 */
    uint8_t unnamed_3c[0x4c];
};

_Static_assert(sizeof(struct attributes) == 0x88, "attribute block size");
_Static_assert(offsetof(struct attributes, layer) == 0x14, "layer");
_Static_assert(offsetof(struct attributes, key) == 0x38, "key");

enum {
    FORMAT_PIXELS = 1,
    /* Stock's value for a node drawn with its own alpha only. */
    ALPHA_MODE_NONE = 2,
    LAYER_MAX = 23,
    /* Stock's own wait for a composition, and how many of them this waits:
     * a second at the kernel's millisecond tick, where a composition takes
     * a few. */
    SETTLE_TICKS = 3,
    SETTLE_WAITS = 333,
    /* The vector graphics library's name for pixels of red, green, blue and
     * alpha bytes, not premultiplied: what the create uploads with. */
    VG_PIXELS = 1,
    /* The node's tag, which no stock node carries. */
    KEY = 'F' | 'M' << 8 | 'S' << 16 | 'D' << 24,
};

typedef void *(*create_fn)(const struct attributes *attributes, const uint32_t *pixels,
                           const uint16_t *size, uint32_t format, uint32_t flag);
typedef void (*show_fn)(void *node, uint32_t visible);
typedef void (*destroy_fn)(void *node);
typedef int (*delay_fn)(uint32_t ticks);
typedef int (*lock_fn)(void);
typedef void (*sub_data_fn)(uint32_t handle, const void *pixels, int32_t row_bytes, uint32_t format,
                            int32_t x, int32_t y, int32_t width, int32_t height);
typedef int (*flush_fn)(void (*callback)(void));
typedef int (*semaphore_take_fn)(uint32_t id, int32_t ticks);
typedef int (*semaphore_give_fn)(uint32_t id);
typedef int (*property_get_fn)(uint32_t property, void *value);
typedef void (*mode_size_fn)(uint32_t mode, uint32_t kind, uint32_t *width, uint32_t *height);

/* image/order defines these three when the build has it, image/waits the
 * fourth. These are the
 * answers of a build without it: no picture can be kept on top (a null node
 * asks whether one could be), and no composition is counted. */
#define NO_ORDER (-2)
__attribute__((weak)) int FM_StockDisplayXp5_imageKeepOnTop(void *node, uint8_t layer)
{
    (void)node;
    (void)layer;
    return NO_ORDER;
}

__attribute__((weak)) void FM_StockDisplayXp5_imageLeaveOnTop(void *node)
{
    (void)node;
}

__attribute__((weak)) uint32_t FM_StockDisplayXp5_imagesComposed(void)
{
    return 0;
}

/* image/waits defines this when the build has it: 1 while a task of stock's
 * may be asleep waiting for the composition under way. The answer of a
 * build without it says that the build cannot tell. */
#define NO_WAITS (-1)
__attribute__((weak)) int FM_StockDisplayXp5_stockWaits(void)
{
    return NO_WAITS;
}

static void lock(void)
{
    ((lock_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_LOCK)();
}

static void unlock(void)
{
    ((lock_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_UNLOCK)();
}

static void redraw(void)
{
    *(volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_REDRAW_WORD = 1;
}

/* The single-precision bit pattern of an integer below 2^24. */
static uint32_t number(int value)
{
    uint32_t sign = 0, magnitude = (uint32_t)value, exponent;
    if (value < 0) {
        sign = 0x80000000u;
        magnitude = (uint32_t)-value;
    }
    if (!magnitude)
        return 0;
    exponent = 31u - (uint32_t)__builtin_clz(magnitude);
    magnitude = exponent <= 23u ? magnitude << (23u - exponent) : magnitude >> (exponent - 23u);
    return sign | (127u + exponent) << 23 | (magnitude & 0x7fffffu);
}

uint32_t FM_StockDisplay_imageOutput(void)
{
    uint32_t mode = 0;
    ((property_get_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_PROPERTY_GET)(
        STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_OUTPUT_PROPERTY, &mode);
    return mode;
}

/* A whole single-precision number below 2^16 from its bit pattern; 0 for
 * any other. */
static uint16_t whole(uint32_t bits)
{
    const uint32_t exponent = bits >> 23, digits = (bits & 0x7fffffu) | 0x800000u;
    uint32_t below;
    if (exponent < 127u || exponent > 127u + 15u)
        return 0;
    below = 127u + 23u - exponent;
    return digits & ((1u << below) - 1u) ? 0 : (uint16_t)(digits >> below);
}

/* The frame of the output the display task composes for next, in pixels,
 * and the canvas on it. */
struct output {
    uint16_t frame_width, frame_height, width, height;
};

static struct output output(void)
{
    uint32_t width = 0, height = 0;
    struct output out;
    ((mode_size_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_MODE_SIZE)(
        FM_StockDisplay_imageOutput(), 0, &width, &height);
    out.frame_width = whole(width);
    out.frame_height = whole(height);
    out.width = STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_CANVAS_WIDTH;
    out.height = STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_CANVAS_HEIGHT;
    if (out.frame_width && out.frame_height) {
        out.width = (uint16_t)(((uint32_t)out.frame_width * out.height + out.frame_height / 2u) /
                               out.frame_height);
    } else {
        /* No frame known: places go to stock as they are. */
        out.frame_width = out.width;
        out.frame_height = out.height;
    }
    return out;
}

void FM_StockDisplay_imageCanvas(uint16_t *width, uint16_t *height)
{
    const struct output now = output();
    *width = now.width;
    *height = now.height;
}

void FM_StockDisplay_imageFrame(uint16_t *width, uint16_t *height)
{
    const struct output now = output();
    *width = now.frame_width;
    *height = now.frame_height;
}

/* A canvas coordinate as a frame pixel, to the nearest. */
static int pixel(int units, uint16_t frame, uint16_t canvas)
{
    const int scaled = units * frame;
    return scaled < 0 ? -((canvas / 2 - scaled) / canvas) : (scaled + canvas / 2) / canvas;
}

void *FM_StockDisplay_imageCreate(const uint32_t *pixels, uint16_t width, uint16_t height,
                                  const struct FM_StockDisplayImagePlace *place)
{
    struct attributes attributes;
    const uint16_t size[3] = {width, height, width};
    const struct output now = output();
    int left, top, right, bottom;
    void *node;
    if (place->on_top && FM_StockDisplayXp5_imageKeepOnTop(0, 0) == NO_ORDER)
        return 0;
    /* Both edges are scaled, not the size, so that pictures that touch on
     * the canvas touch on the frame. */
    left = pixel(place->left, now.frame_width, now.width);
    top = pixel(place->top, now.frame_height, now.height);
    right = pixel(place->left + place->shown_width, now.frame_width, now.width);
    bottom = pixel(place->top + place->shown_height, now.frame_height, now.height);
    for (size_t i = 0; i < sizeof attributes; ++i)
        ((unsigned char *)&attributes)[i] = 0;
    attributes.x = number(left);
    attributes.y = number(top);
    attributes.shown_width = (uint16_t)(right - left);
    attributes.shown_height = (uint16_t)(bottom - top);
    attributes.clip_x = (int16_t)left;
    attributes.clip_y = (int16_t)top;
    attributes.clip_width = attributes.shown_width;
    attributes.clip_height = attributes.shown_height;
    attributes.layer = place->layer > LAYER_MAX ? LAYER_MAX : place->layer;
    attributes.clip_enable = 1;
    attributes.alpha_mode = ALPHA_MODE_NONE;
    attributes.key = KEY;
    node = ((create_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_CREATE)(
        &attributes, pixels, size, FORMAT_PIXELS, 1);
    if (!node)
        return 0;
    if (place->on_top && FM_StockDisplayXp5_imageKeepOnTop(node, attributes.layer)) {
        ((destroy_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_DESTROY)(node);
        return 0;
    }
    ((show_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_SHOW)(node, 1);
    return node;
}

void FM_StockDisplay_imageDestroy(void *image)
{
    if (!image)
        return;
    FM_StockDisplayXp5_imageLeaveOnTop(image);
    ((destroy_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_DESTROY)(image);
}

int FM_StockDisplay_imageUpdate(void *image, const uint32_t *pixels, uint16_t width,
                                uint16_t height)
{
    uint32_t handle;
    if (!image || !pixels)
        return -1;
    lock();
    handle = *(const uint32_t *)((const unsigned char *)image +
                                 STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_HANDLE_OFFSET);
    if (handle)
        ((sub_data_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_VG_IMAGE_SUB_DATA)(
            handle, pixels, (int32_t)width * 4, VG_PIXELS, 0, 0, width, height);
    unlock();
    if (!handle)
        return -1;
    redraw();
    return 0;
}

int FM_StockDisplay_imagesCompose(void)
{
    /* After stock ended its display nothing composes, and a request would
     * reach a composing task whose objects are gone. */
    if (!*(const volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_OPEN_COUNT)
        return 0;
    redraw();
    if (*(const volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_ACTIVE_WORD)
        return 0;
    ((flush_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_COMPOSE_FLUSH)(0);
    return 1;
}

/* For checks and emulator runs: what the request for a repeating caller
 * answered. */
struct FM_StockDisplayXp5Requests {
    uint32_t asked;
    /* Not asked: stock's display ended; a display update under way; stock's
     * update end held its semaphore; a composition under way; a task of
     * stock's waiting for the last one; the build cannot tell. */
    uint32_t ended, updating, yielded, composing, waited, untold;
};
struct FM_StockDisplayXp5Requests FM_StockDisplayXp5_requests;

int FM_StockDisplay_imagesComposeIfFree(void)
{
    struct FM_StockDisplayXp5Requests *count = &FM_StockDisplayXp5_requests;
    const volatile uint32_t *busy =
        (const volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_COMPOSE_BUSY_WORD;
    if (!*(const volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_OPEN_COUNT) {
        ++count->ended;
        return 0;
    }
    const int waits = FM_StockDisplayXp5_stockWaits();
    if (waits == NO_WAITS) {
        /* Without the part that sees stock wait, asking again and again
         * would hold stock up: this build does not. */
        ++count->untold;
        return 0;
    }
    if (*(const volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_ACTIVE_WORD) {
        /* Its end asks, with the redraw word. */
        redraw();
        ++count->updating;
        return 0;
    }
    if (waits) {
        /* Stock's turn: its task looks again when its sleep ends. */
        ++count->waited;
        return 0;
    }
    if (((semaphore_take_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_SEMAPHORE_TAKE)(
            STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_END_SEMAPHORE, 0)) {
        ++count->yielded;
        return 0;
    }
    if (*busy == 1) {
        ((semaphore_give_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_SEMAPHORE_GIVE)(
            STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_END_SEMAPHORE);
        ++count->composing;
        return 0;
    }
    /* The busy word is clear and stock's update end cannot start: the
     * flush does not wait. */
    redraw();
    ((flush_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_COMPOSE_FLUSH)(0);
    ((semaphore_give_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_SEMAPHORE_GIVE)(
        STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_END_SEMAPHORE);
    ++count->asked;
    return 1;
}

uint32_t FM_StockDisplay_imagesComposed(void)
{
    return FM_StockDisplayXp5_imagesComposed();
}

int FM_StockDisplay_imagesSettle(void)
{
    const volatile uint32_t *busy =
        (const volatile uint32_t *)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_COMPOSE_BUSY_WORD;
    int waits;
    for (waits = 0; *busy == 1; ++waits) {
        if (waits == SETTLE_WAITS)
            return 0;
        ((delay_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_STOCK_TASK_DELAY)(SETTLE_TICKS);
    }
    return 1;
}
