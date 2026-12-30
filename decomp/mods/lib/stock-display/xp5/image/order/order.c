/* Pictures kept on top of their layer (FM_StockDisplayImagePlace.on_top),
 * for the X-Processor 5 display task.
 *
 * Stock composes on another task: a routine there takes the display
 * task's lock, draws every shown node of every layer, layer 23 first and
 * layer 0 last, each layer's list from its head, and releases the lock. A
 * node is appended to its layer's list when it is created
 * (STOCK_IMAGE_LAYER_ADD(layer, node)); STOCK_IMAGE_LAYER_REMOVE(node)
 * unlinks it. So an item stock creates after a picture is drawn over it.
 *
 * The part hooks that routine's call of the lock (arch/aarch64/compose.c)
 * and, lock held, unlinks and appends the pictures kept here, so every
 * composition draws them after whatever stock created meanwhile. The lock
 * (STOCK_IMAGE_LOCK, STOCK_IMAGE_UNLOCK) is one kernel object and not
 * recursive: the display task takes it here only around a change of the
 * list below, never across a stock call that takes it.
 *
 * A picture is placed for the output (rear screen, viewfinder) stock was
 * set to when it was created. Stock changes its output at the start of a
 * composition, and can do so before the picture's owner has run again
 * (the eye sensor: the owner makes its pictures again a few compositions
 * later). So in the composition that changes the output, each kept
 * picture made for another output is placed again for the new one: its
 * place, its scale and its clip, the node fields stock's node draw reads
 * on every composition, are scaled by the new frame over the old one, edge
 * by edge to the nearest pixel, so the page fills the new frame (stretched
 * where the two frames' shapes differ) until its owner replaces it. Back
 * on its own output a picture gets its own fields again. The fields are
 * plain values the node's setters store (STOCK_IMAGE_NODE_POSITION: x, y;
 * STOCK_IMAGE_NODE_PIXELS: the image's width and height;
 * STOCK_IMAGE_NODE_SCALE: shown size over pixels; STOCK_IMAGE_NODE_CLIP:
 * x, y, width, height in whole pixels), all single-precision numbers but
 * the clip, written here as bit patterns: this file uses no
 * floating-point register. When either output's frame is not known
 * (STOCK_DISPLAY_MODE_SIZE gives no whole pixels), such a picture is taken
 * off its layer's list instead and not appended, which keeps it from being
 * drawn, and is appended again when the output is its own once more or
 * before it is destroyed, because stock's destroy frees only a node it
 * finds in a list. */
#include <stdint.h>
#include "../../../include/fm_stock_display_image.h"
#include "stock_display_xp5_image_order_target.generated.h"

enum { ON_TOP = FM_STOCK_DISPLAY_IMAGES_ON_TOP };

typedef int (*lock_fn)(void);
typedef int (*layer_add_fn)(uint32_t layer, void *node);
typedef int (*layer_remove_fn)(void *node);
typedef int (*property_get_fn)(uint32_t property, void *value);
typedef void (*mode_size_fn)(uint32_t mode, uint32_t kind, uint32_t *width, uint32_t *height);

/* The node fields a placement changes. */
struct placement {
    uint32_t x, y;           /* single-precision */
    uint32_t scale_x, scale_y;
    int32_t clip[4];
};

/* The pictures kept on top, in the order of their creation, with no gap.
 * Written by the display task and read by the composing task, both under
 * stock's lock. */
static struct {
    void *node;
    /* The output stock was set to when the picture was created, and the
     * one its fields are placed for now. */
    uint32_t output, placed;
    /* Its fields as created. */
    struct placement own;
    uint8_t layer;
    /* Off its layer's list: made for another output than stock's, and
     * not placed for it. */
    uint8_t held;
} on_top[ON_TOP];
static uint32_t composed, placements;


static void lock(void)
{
    ((lock_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_LOCK)();
}

static void unlock(void)
{
    ((lock_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_UNLOCK)();
}

/* The output the display task is set to
 * (STOCK_DISPLAY_PROPERTY_GET(STOCK_DISPLAY_OUTPUT_PROPERTY, &output)):
 * the one its next composition draws for. */
static uint32_t output_set(void)
{
    uint32_t output = 0;
    ((property_get_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_DISPLAY_PROPERTY_GET)(
        STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_DISPLAY_OUTPUT_PROPERTY, &output);
    return output;
}

static int append(uint8_t layer, void *node)
{
    return ((layer_add_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_LAYER_ADD)(layer, node);
}

static int unlink(void *node)
{
    return ((layer_remove_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_LAYER_REMOVE)(node);
}

/* ---- Numbers ------------------------------------------------------------ */

/* A whole single-precision number from 0 to 2^16 - 1 from its bit pattern;
 * -1 for any other. */
static int32_t whole(uint32_t bits)
{
    const uint32_t exponent = bits >> 23, digits = (bits & 0x7fffffu) | 0x800000u;
    uint32_t below;
    if (!bits)
        return 0;
    if (exponent < 127u || exponent > 127u + 15u)
        return -1;
    below = 127u + 23u - exponent;
    return digits & ((1u << below) - 1u) ? -1 : (int32_t)(digits >> below);
}

/* The single-precision bit pattern of a whole number from 0 to 2^24. */
static uint32_t number(uint32_t value)
{
    uint32_t exponent;
    if (!value)
        return 0;
    exponent = 31u - (uint32_t)__builtin_clz(value);
    return (127u + exponent) << 23 | ((value << (23u - exponent)) & 0x7fffffu);
}

/* The single-precision bit pattern of top / bottom, both from 1 to 2^16 - 1,
 * to the nearest. */
static uint32_t quotient(uint32_t top, uint32_t bottom)
{
    /* Within [2^24, 2^56): at least 25 digits to round from. */
    uint64_t digits = ((uint64_t)top << 40) / bottom;
    int shift = 0, exponent;
    while (digits >> shift >= (1u << 24))
        ++shift;
    digits = shift ? (digits + (1ull << (shift - 1))) >> shift : digits;
    if (digits >> 24) {
        digits >>= 1;
        ++shift;
    }
    exponent = 23 + shift - 40;
    return (uint32_t)(127 + exponent) << 23 | ((uint32_t)digits & 0x7fffffu);
}

/* ---- Node fields -------------------------------------------------------- */

static uint32_t *field(void *node, uintptr_t offset)
{
    return (uint32_t *)((unsigned char *)node + offset);
}

static struct placement read_placement(void *node)
{
    const uint32_t *position = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_POSITION);
    const uint32_t *scale = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_SCALE);
    const uint32_t *clip = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_CLIP);
    return (struct placement){
        .x = position[0], .y = position[1], .scale_x = scale[0], .scale_y = scale[1],
        .clip = {(int32_t)clip[0], (int32_t)clip[1], (int32_t)clip[2], (int32_t)clip[3]},
    };
}

static void write_placement(void *node, const struct placement *placement)
{
    uint32_t *position = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_POSITION);
    uint32_t *scale = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_SCALE);
    uint32_t *clip = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_CLIP);
    position[0] = placement->x;
    position[1] = placement->y;
    scale[0] = placement->scale_x;
    scale[1] = placement->scale_y;
    for (int index = 0; index < 4; ++index)
        clip[index] = (uint32_t)placement->clip[index];
}

/* An output's frame in whole pixels; 0 when stock gives none. */
static int frame(uint32_t output, uint32_t *width, uint32_t *height)
{
    uint32_t w = 0, h = 0;
    int32_t pixels_wide, pixels_high;
    ((mode_size_fn)(uintptr_t)STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_DISPLAY_MODE_SIZE)(output, 0, &w, &h);
    pixels_wide = whole(w);
    pixels_high = whole(h);
    if (pixels_wide <= 0 || pixels_high <= 0)
        return 0;
    *width = (uint32_t)pixels_wide;
    *height = (uint32_t)pixels_high;
    return 1;
}

/* An edge on the old frame, on the new one, to the nearest pixel. */
static uint32_t edge(uint32_t at, uint32_t to, uint32_t from)
{
    return (at * to + from / 2u) / from;
}

/* `own`, the fields of a picture made for a frame of from_width by
 * from_height pixels whose image is pixel_width by pixel_height, placed
 * for a frame of to_width by to_height. 0 when the picture is not a whole
 * rectangle of whole pixels inside its frame. */
static int scaled(const struct placement *own, uint32_t pixel_width, uint32_t pixel_height,
                  uint32_t from_width, uint32_t from_height, uint32_t to_width, uint32_t to_height,
                  struct placement *out)
{
    const int32_t left = whole(own->x), top = whole(own->y);
    uint32_t new_left, new_top, new_right, new_bottom;
    if (left < 0 || top < 0 || own->clip[0] != left || own->clip[1] != top || own->clip[2] <= 0 ||
        own->clip[3] <= 0 || (uint32_t)(left + own->clip[2]) > from_width ||
        (uint32_t)(top + own->clip[3]) > from_height || !pixel_width || !pixel_height ||
        pixel_width >= 1u << 16 || pixel_height >= 1u << 16)
        return 0;
    new_left = edge((uint32_t)left, to_width, from_width);
    new_top = edge((uint32_t)top, to_height, from_height);
    new_right = edge((uint32_t)(left + own->clip[2]), to_width, from_width);
    new_bottom = edge((uint32_t)(top + own->clip[3]), to_height, from_height);
    if (new_right <= new_left || new_bottom <= new_top)
        return 0;
    *out = (struct placement){
        .x = number(new_left), .y = number(new_top),
        .scale_x = quotient(new_right - new_left, pixel_width),
        .scale_y = quotient(new_bottom - new_top, pixel_height),
        .clip = {(int32_t)new_left, (int32_t)new_top, (int32_t)(new_right - new_left),
                 (int32_t)(new_bottom - new_top)},
    };
    return 1;
}

/* Place entry `index` for `output`; 0 when it cannot be. Lock held. */
static int place(unsigned int index, uint32_t output)
{
    void *node = on_top[index].node;
    const uint32_t *pixels = field(node, STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_PIXELS);
    struct placement placement;
    uint32_t from_width, from_height, to_width, to_height;
    int32_t pixel_width, pixel_height;
    if (output == on_top[index].output) {
        write_placement(node, &on_top[index].own);
        return 1;
    }
    pixel_width = whole(pixels[0]);
    pixel_height = whole(pixels[1]);
    if (pixel_width <= 0 || pixel_height <= 0 ||
        !frame(on_top[index].output, &from_width, &from_height) ||
        !frame(output, &to_width, &to_height) ||
        !scaled(&on_top[index].own, (uint32_t)pixel_width, (uint32_t)pixel_height, from_width,
                from_height, to_width, to_height, &placement))
        return 0;
    write_placement(node, &placement);
    ++placements;
    return 1;
}

/* The entry of `node` (0 finds the first free one), or ON_TOP. */
static unsigned int find(const void *node)
{
    unsigned int index;
    for (index = 0; index < ON_TOP && on_top[index].node != node; ++index) {}
    return index;
}

/* Keep a created node above the other items of its layer from the next
 * composition on. 0, or -1 when as many are kept as the header allows. */
int FM_StockDisplayXp5_imageKeepOnTop(void *node, uint8_t layer)
{
    unsigned int entry;
    uint32_t output;
    /* image.c asks with a null node whether the build has this part. */
    if (!node)
        return -1;
    entry = find(0);
    output = output_set();
    if (entry == ON_TOP)
        return -1;
    lock();
    on_top[entry].layer = layer;
    on_top[entry].output = on_top[entry].placed = output;
    on_top[entry].own = read_placement(node);
    on_top[entry].held = 0;
    on_top[entry].node = node;
    unlock();
    return 0;
}

/* Before a kept node is destroyed. */
void FM_StockDisplayXp5_imageLeaveOnTop(void *node)
{
    unsigned int entry = node ? find(node) : ON_TOP;
    if (entry == ON_TOP)
        return;
    lock();
    if (on_top[entry].held)
        append(on_top[entry].layer, node);
    for (; entry + 1 < ON_TOP; ++entry)
        on_top[entry] = on_top[entry + 1];
    on_top[ON_TOP - 1].node = 0;
    unlock();
}

/* Stock's composing task, in place of its call of the lock: with the lock
 * held, each kept picture is placed for the output set when it is placed
 * for another, and goes to the end of its layer's list, or off the list
 * when it cannot be placed. The unlink frees the list entry the append
 * then takes, so the append cannot fail. */
void FM_StockDisplayXp5_imagesComposing(void)
{
    const uint32_t output = output_set();
    unsigned int index;
    lock();
    for (index = 0; index < ON_TOP && on_top[index].node; ++index) {
        void *node = on_top[index].node;
        if (!on_top[index].held && unlink(node))
            continue;
        if (on_top[index].placed != output && place(index, output))
            on_top[index].placed = output;
        on_top[index].held = on_top[index].placed != output;
        if (!on_top[index].held)
            append(on_top[index].layer, node);
    }
    ++composed;
}

uint32_t FM_StockDisplayXp5_imagesComposed(void)
{
    return composed;
}

/* How often a picture was placed for another output than its own. */
uint32_t FM_StockDisplayXp5_imagesPlaced(void)
{
    return placements;
}
