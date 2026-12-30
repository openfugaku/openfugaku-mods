/* FM_StockDisplay_imageCreate hands stock the attribute block that showed a
 * picture in the emulated X-E5 1.12:
 * every byte is compared. A created node is shown; a refused one is not.
 * The update uploads to the node's own image under stock's lock, which
 * hangs when taken twice, and the request composes outside a display
 * update. This build has no
 * part that orders pictures (image/order, checked there with this one): a
 * picture that asks to stay on top is refused. The canvas and the scaling
 * of a place follow the output the display task composes for
 *. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fm_stock_display_image.h"
#include "stock_display_xp5_image_target.generated.h"

/* A node as far as the part reads one: the image handle at the located
 * offset. */
struct node {
    uint8_t unnamed_00[STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_HANDLE_OFFSET];
    uint32_t handle;
};

static unsigned char seen[0x88];
static const uint32_t *seen_pixels;
static uint16_t seen_size[3];
static uint32_t seen_format, seen_flag, shows, destroys, creates;
static void *answer, *shown, *destroyed;
volatile uint32_t check_busy, check_redraw, check_update_active;
volatile uint32_t check_open_count = 1;
/* Stock's semaphore of its update end, which this build never takes. */
static int semaphore_held, takes, gives;

int check_semaphore_take(uint32_t id, int32_t ticks)
{
    (void)id;
    (void)ticks;
    ++takes;
    semaphore_held = 1;
    return 0;
}

int check_semaphore_give(uint32_t id)
{
    (void)id;
    ++gives;
    semaphore_held = 0;
    return 0;
}
static int delays, delay_ticks, busy_for;
static int locked, lock_twice, unlocked_work, locks, flushes, flushed_with_redraw;
static void (*flush_callback)(void);

/* The last upload. */
static struct {
    uint32_t handle, format;
    const void *pixels;
    int row_bytes, x, y, width, height, count;
} upload;

int check_lock(void)
{
    lock_twice += locked;
    locked = 1;
    ++locks;
    return 0;
}

int check_unlock(void)
{
    unlocked_work += !locked;
    locked = 0;
    return 0;
}

void check_sub_data(uint32_t handle, const void *pixels, int32_t row_bytes, uint32_t format,
                    int32_t x, int32_t y, int32_t width, int32_t height)
{
    unlocked_work += !locked;
    upload.handle = handle;
    upload.format = format;
    upload.pixels = pixels;
    upload.row_bytes = row_bytes;
    upload.x = x;
    upload.y = y;
    upload.width = width;
    upload.height = height;
    ++upload.count;
}

/* The outputs a client sets the display task to: the rear screen, whose frame is the canvas
 * of the stub's located values; a viewfinder 1.6 times as fine; and modes
 * whose frame stock gives as nothing or as no whole number of pixels. */
enum { REAR = 10, FINDER = 2, NO_FRAME = 0, PART_PIXEL = 7, TOO_LARGE = 8, BELOW_ZERO = 9, MODES };
static uint32_t mode = REAR, mode_asked, kind_asked = 99;

/* The display task's properties: only the output's is a number of four
 * bytes, and any other is a mistake of the part's. */
static int other_properties;

int check_property_get(uint32_t property, void *value)
{
    if (property != STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_OUTPUT_PROPERTY) {
        ++other_properties;
        return -30;
    }
    memcpy(value, &mode, 4);
    return 0;
}

void check_mode_size(uint32_t asked, uint32_t kind, uint32_t *width, uint32_t *height)
{
    float columns = 640.0f, rows = 400.0f;
    mode_asked = asked;
    kind_asked = kind;
    if (asked == FINDER) {
        columns = 960.0f;
        rows = 640.0f;
    } else if (asked == NO_FRAME) {
        columns = rows = 0.0f;
    } else if (asked == PART_PIXEL) {
        columns = 960.5f;
        rows = 640.0f;
    } else if (asked == TOO_LARGE) {
        columns = 960.0f;
        rows = 65536.0f;
    } else if (asked == BELOW_ZERO) {
        columns = -960.0f;
        rows = 640.0f;
    }
    memcpy(width, &columns, 4);
    memcpy(height, &rows, 4);
}

/* Stock's request: it composes when something asked for a redraw. */
int check_flush(void (*callback)(void))
{
    ++flushes;
    flush_callback = callback;
    flushed_with_redraw += check_redraw != 0;
    check_redraw = 0;
    return 0;
}

/* Stock's create takes the lock itself. */
void *check_create(const struct attributes *attributes, const uint32_t *pixels, const uint16_t *size,
                   uint32_t format, uint32_t flag)
{
    check_lock();
    memcpy(seen, attributes, sizeof seen);
    memcpy(seen_size, size, sizeof seen_size);
    seen_pixels = pixels;
    seen_format = format;
    seen_flag = flag;
    ++creates;
    check_unlock();
    return answer;
}

void check_show(void *node, uint32_t visible)
{
    shown = node;
    shows += visible;
    check_redraw = 1;
}

void check_destroy(void *node)
{
    check_lock();
    destroyed = node;
    ++destroys;
    check_unlock();
    check_redraw = 1;
}

/* Stock's composing finishes while the caller sleeps. */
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

/* The attribute block's place: position as numbers, shown size and clip. */
static int placed(float x, float y, int width, int height)
{
    float seen_x, seen_y;
    uint16_t shown[2], clip[4];
    memcpy(&seen_x, seen, 4);
    memcpy(&seen_y, seen + 4, 4);
    memcpy(shown, seen + 8, 4);
    memcpy(clip, seen + 0x0c, 8);
    return seen_x == x && seen_y == y && shown[0] == width && shown[1] == height &&
           (int16_t)clip[0] == (int)x && (int16_t)clip[1] == (int)y && clip[2] == width &&
           clip[3] == height;
}

static int outputs(void)
{
    static uint32_t pixels[4];
    static int node;
    uint16_t width = 0, height = 0;
    struct FM_StockDisplayImagePlace place = {.left = 3, .top = 96, .shown_width = 597, .shown_height = 96};
    int ok = 1;
    answer = &node;

    mode = REAR;
    FM_StockDisplay_imageCanvas(&width, &height);
    ok &= expect("the rear screen's canvas is its frame", width == 640 && height == 400);
    ok &= expect("the frame asked for is that output's, for a plain node",
                 mode_asked == REAR && kind_asked == 0);
    ok &= expect("the output is the one the display task is set to",
                 FM_StockDisplay_imageOutput() == REAR);

    mode = FINDER;
    ok &= expect("another output, another number", FM_StockDisplay_imageOutput() == FINDER);
    FM_StockDisplay_imageCanvas(&width, &height);
    ok &= expect("the viewfinder's canvas has the same rows and square units",
                 width == 600 && height == 400 && mode_asked == FINDER);
    FM_StockDisplay_imageFrame(&width, &height);
    ok &= expect("its frame is the output's pixels", width == 960 && height == 640);
    /* 3 * 1.6 = 4.8, 96 * 1.6 = 153.6, right edge 960, bottom 307.2. */
    ok &= expect("a place is taken", FM_StockDisplay_imageCreate(pixels, 597, 96, &place) == &node);
    ok &= expect("a place is scaled to the frame, each edge to the nearest pixel",
                 placed(5.0f, 154.0f, 955, 153));
    ok &= expect("the picture's own size is not", seen_size[0] == 597 && seen_size[1] == 96);
    place.top = 192;
    FM_StockDisplay_imageCreate(pixels, 597, 96, &place);
    ok &= expect("the picture below starts where the one above ends",
                 placed(5.0f, 307.0f, 955, 154));
    place.left = -1;
    place.top = -3;
    place.shown_width = 11;
    place.shown_height = 6;
    /* -1.6, -4.8, right edge 16, bottom 4.8. */
    FM_StockDisplay_imageCreate(pixels, 11, 6, &place);
    ok &= expect("a place left of and above the canvas is scaled the same way",
                 placed(-2.0f, -5.0f, 18, 10));

    place = (struct FM_StockDisplayImagePlace){.left = 1, .top = 1, .shown_width = 1, .shown_height = 1};
    /* Edges at 1.6 and 3.2: one pixel, where a scaled size would be two. */
    FM_StockDisplay_imageCreate(pixels, 1, 1, &place);
    ok &= expect("the far edges are scaled, not the size", placed(2.0f, 2.0f, 1, 1));

    for (mode = NO_FRAME; mode < MODES; mode = mode == NO_FRAME ? PART_PIXEL : mode + 1) {
        place = (struct FM_StockDisplayImagePlace){.left = 3, .top = 96, .shown_width = 597, .shown_height = 96};
        width = height = 0;
        FM_StockDisplay_imageCanvas(&width, &height);
        ok &= expect("an output with no frame of whole pixels has the body's canvas",
                     width == 640 && height == 400);
        FM_StockDisplay_imageCreate(pixels, 597, 96, &place);
        ok &= expect("and takes a place as it is", placed(3.0f, 96.0f, 597, 96));
    }
    ok &= expect("no other property of the display task is read", other_properties == 0);
    mode = REAR;
    answer = 0;
    return ok;
}

static int update_and_request(void)
{
    static struct node picture = {.handle = 0x321};
    static uint32_t pixels[8];
    int ok = 1, taken;

    /* In place: the node's own image, whole, with the caller's pixels. */
    check_redraw = 0;
    taken = locks;
    creates = 0;
    destroys = 0;
    ok &= expect("an update is taken", FM_StockDisplay_imageUpdate(&picture, pixels, 4, 2) == 0);
    ok &= expect("the upload goes to the picture's image",
                 upload.count == 1 && upload.handle == 0x321 && upload.pixels == pixels);
    ok &= expect("rows of four bytes a pixel, the whole picture, as red green blue alpha",
                 upload.row_bytes == 16 && upload.x == 0 && upload.y == 0 && upload.width == 4 &&
                 upload.height == 2 && upload.format == 1);
    ok &= expect("the lock is taken once around the upload and released",
                 locks == taken + 1 && !locked && !lock_twice && !unlocked_work);
    ok &= expect("an update asks stock for a redraw", check_redraw == 1);
    ok &= expect("an update creates and destroys nothing", creates == 0 && destroys == 0);
    ok &= expect("no picture, no update",
                 FM_StockDisplay_imageUpdate(0, pixels, 4, 2) == -1 &&
                 FM_StockDisplay_imageUpdate(&picture, 0, 4, 2) == -1 && upload.count == 1);
    picture.handle = 0;
    check_redraw = 0;
    ok &= expect("a picture without an image is not updated",
                 FM_StockDisplay_imageUpdate(&picture, pixels, 4, 2) == -1 && upload.count == 1 &&
                 check_redraw == 0 && !locked);

    /* The request. */
    check_update_active = 1;
    ok &= expect("inside a display update the asking is left to its end",
                 FM_StockDisplay_imagesCompose() == 0 && flushes == 0 && check_redraw == 1);
    check_update_active = 0;
    check_redraw = 0;
    flush_callback = (void (*)(void))expect;
    ok &= expect("outside one stock is asked", FM_StockDisplay_imagesCompose() == 1 && flushes == 1);
    ok &= expect("with the redraw word set, so that it composes although nothing of stock's changed",
                 flushed_with_redraw == 1);
    ok &= expect("and with no callback of the caller's", flush_callback == 0);
    ok &= expect("the request takes no lock of the part's", !locked && !lock_twice);
    check_open_count = 0;
    check_redraw = 0;
    ok &= expect("after stock ended its display nothing is asked",
                 FM_StockDisplay_imagesCompose() == 0 && flushes == 1 && check_redraw == 0);
    check_open_count = 1;
    return ok;
}

/* The request of a caller that asks again and again needs the part that
 * sees stock wait (image/waits, checked there with this one): this build
 * has none, and never asks. */
static int repeating_request(void)
{
    int ok = 1;
    flushes = 0;
    takes = 0;
    check_busy = check_redraw = check_update_active = 0;
    check_open_count = 1;
    ok &= expect("without the part that sees stock wait nothing is asked",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && FM_StockDisplay_imagesComposeIfFree() == 0 &&
                 flushes == 0 && takes == 0 && check_redraw == 0);
    ok &= expect("and the one request still works", FM_StockDisplay_imagesCompose() == 1 && flushes == 1);
    return ok;
}

int main(void)
{
    static uint32_t pixels[4];
    static int node;
    const struct FM_StockDisplayImagePlace place = {
        .left = 3, .top = 96, .shown_width = 720, .shown_height = 96, .layer = 30,
    };
    unsigned char expected[0x88] = {0};
    const float x = 3.0f, y = 96.0f;
    int ok = 1;

    memcpy(expected, &x, 4);
    memcpy(expected + 4, &y, 4);
    expected[0x08] = 0xd0; expected[0x09] = 0x02; /* shown 720 */
    expected[0x0a] = 96;
    expected[0x0c] = 3;                           /* clip */
    expected[0x0e] = 96;
    expected[0x10] = 0xd0; expected[0x11] = 0x02;
    expected[0x12] = 96;
    expected[0x14] = 23;                          /* the highest layer stock accepts */
    expected[0x15] = 1;
    expected[0x17] = 2;
    memcpy(expected + 0x38, "FMSD", 4);

    answer = &node;
    ok &= expect("returns the node", FM_StockDisplay_imageCreate(pixels, 2, 2, &place) == &node);
    ok &= expect("attribute bytes", !memcmp(seen, expected, sizeof seen));
    ok &= expect("pixels as given", seen_pixels == pixels && seen_format == 1 && seen_flag == 1);
    ok &= expect("size and stride in pixels", seen_size[0] == 2 && seen_size[1] == 2 && seen_size[2] == 2);
    ok &= expect("shown once", shown == &node && shows == 1);
    ok &= expect("stock's create is called with its lock free", !lock_twice && !locked);

    {
        /* Without the part that orders pictures, one that asks to stay on
         * top is refused before stock is asked, so that it cannot be
         * covered unnoticed. */
        struct FM_StockDisplayImagePlace top = place;
        top.on_top = 1;
        creates = 0;
        ok &= expect("a picture on top is refused without the ordering part",
                     FM_StockDisplay_imageCreate(pixels, 2, 2, &top) == 0 && creates == 0 &&
                     shows == 1);
        ok &= expect("and no composition is counted", FM_StockDisplay_imagesComposed() == 0);
    }

    answer = 0;
    ok &= expect("a refusal returns 0", FM_StockDisplay_imageCreate(pixels, 2, 2, &place) == 0);
    ok &= expect("a refused picture is not shown", shows == 1);

    FM_StockDisplay_imageDestroy(0);
    ok &= expect("no picture, no destroy", destroys == 0);
    FM_StockDisplay_imageDestroy(&node);
    ok &= expect("destroys the node", destroys == 1 && destroyed == &node && !lock_twice);

    {
        uint16_t width = 0, height = 0;
        FM_StockDisplay_imageCanvas(&width, &height);
        ok &= expect("the canvas is the body's", width == 640 && height == 400);
    }
    ok &= outputs();
    ok &= expect("nothing composing: settled without a sleep",
                 FM_StockDisplay_imagesSettle() == 1 && delays == 0);
    /* Stock's other values of the word are not a composition under way. */
    check_busy = 2;
    ok &= expect("only 1 is busy", FM_StockDisplay_imagesSettle() == 1 && delays == 0);
    check_busy = 1;
    busy_for = 4;
    ok &= expect("sleeps until the composing is done",
                 FM_StockDisplay_imagesSettle() == 1 && delays == 4 && delay_ticks == 12);
    check_busy = 1;
    busy_for = 0;
    delays = 0;
    ok &= expect("gives up after a bounded wait",
                 FM_StockDisplay_imagesSettle() == 0 && delays == 333 && check_busy == 1);
    check_busy = 0;
    ok &= expect("pixel order", FM_STOCK_DISPLAY_IMAGE_PIXEL(1, 2, 3, 4) == 0x01020304u);
    ok &= update_and_request();
    ok &= repeating_request();
    return ok ? 0 : 1;
}
