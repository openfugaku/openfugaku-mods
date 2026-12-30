#include "StockDisplay.h"
#include "rec_display.h"
#include "session_platform.h"

#include "assets.h"
#include "focal_banners.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "fm_image_resample.h"
#include "fm_osd_capture.h"
#include "fm_screen.h"
#include "x70_glyphs.h"
#include "x70_spare_memory.h"
#include "x70_vectors.h"
#include "x70mod.h"

#include <stdint.h>
#include <string.h>

/* The most items the layer lays out in one frame: two elements each, inside
 * the root's element budget beside the crosses and overlays. A busier frame
 * is stock's to draw. */
#define STOCK_ITEMS 160u

/* native: the bridge's items (rec_display.c), named by their revision. */
struct stock_key { unsigned int generation; int windowed; unsigned int native; };

/* The generation whose artwork found no paint set: stock draws it. */
/* Written on the UI task, read on stock's overlay task (covers_stock). */
static volatile unsigned int incomplete_generation;

/* The last frame checked: its generation above bit 0, which holds the answer.
 * A generation names one frame's content, and both tasks that ask (the UI
 * task and stock's overlay task) write the same word for it. */
static volatile unsigned int checked_items;

static int items_drawable(const struct FM_OSDCaptureFrame *frame)
{
    unsigned int index, images = 0;

    for (index = 0; index < frame->count; ++index) {
        const struct FM_OSDItem *item = &frame->items[index];
        if (item->type == FM_OSD_IMAGE && ++images > FOCALIZED_STOCK_IMAGES) return 0;
        if (item->type == FM_OSD_ARTWORK &&
            (item->width > X70_VECTORS_MAX_SIZE || item->height > X70_VECTORS_MAX_SIZE))
            return 0;
    }
    return 1;
}

/* A scene stock left empty, as it does for the capture's blackout: Focal
 * shows nothing for it while it has the display. It does not take the
 * display from stock for one, since stock then draws the screen that follows
 * sooner. A frame has no width until stock's first update. */
static int blank(const struct FM_OSDCaptureFrame *frame)
{
    return !frame->count && frame->width && !FM_FocalHost_givenToStock();
}

/* Stock keeps the display when an item exceeds what Focal draws. */
static int drawable(const struct FM_OSDCaptureFrame *frame)
{
    unsigned int checked;

    if (!frame || frame->fallback || (!frame->count && !blank(frame)) || frame->count > STOCK_ITEMS ||
        (incomplete_generation && frame->generation == incomplete_generation)) return 0;
    checked = checked_items;
    if (!frame->generation || checked >> 1 != frame->generation) {
        checked = frame->generation << 1 | (unsigned int)items_drawable(frame);
        checked_items = checked;
    }
    return (int)(checked & 1u);
}

static const struct FM_OSDCaptureFrame *stock_frame(void)
{
    const struct FM_OSDCaptureFrame *frame = FM_OSDCapture_frame();
    return drawable(frame) ? frame : 0;
}

int Focalized_stockDisplayShown(void)
{
    return stock_frame() != 0;
}

static int covers_stock(const struct FM_OSDCaptureFrame *frame)
{
    return Focalized_sessionOwnsScreen() || (drawable(frame) && Focalized_overlayCoversStock());
}

static void capture_changed(void)
{
    if (!Focalized_sessionOwnsScreen()) FM_FocalHost_changed();
}

static const struct FM_OSDCaptureClient capture_client = {
    .covers_stock = covers_stock, .changed = capture_changed};

int Focalized_stockDisplayClaim(void)
{
    return FM_OSDCapture_claim(&capture_client);
}

int Focalized_stockDisplayHeld(void) { return FM_osdCaptureClient != 0; }

/* Stock's live image (the histogram) in a hardware window of its own, in
 * place of Focal drawing it. Stock redraws it several times a second, and on
 * EXR II each GL texture upload waits for the GPU: uploads at stock's rate
 * stalled the X-E2S's USB link (2026-12-16). The window is a screen layer
 * over Focal's, so it shows only while nothing Focal draws could be over it.
 * A body whose screen has no layers draws the item with GL. UI task.
 *
 * The buffers are memory stock lends (two of 140 x 72 x 4 bytes, more than
 * the planned buffers leave of FujiMod's own): when stock refuses, GL draws
 * the item until it leaves the display, and only then is stock asked again. */
#define WINDOW_LAYER 1u
#define MESSAGE_BANNER "stock-messages"

static struct {
    FM_ScreenSession *session;
    /* The display reads buffers[front]; the next copy goes to the other. */
    void *buffers[2];
    unsigned int width, height, front, shown, generation, tried;
    unsigned int refused;           /* stock had no room; cleared when the item leaves the display */
    int index;
} window = {.index = -1};
/* Bytes the window's buffers hold, for tools. */
X70_SHARED volatile unsigned int Focalized_stockWindowBytes;

static int windowed_item(unsigned int generation)
{
    return window.shown && window.generation == generation ? window.index : -1;
}

static int overlaps(const struct FM_OSDItem *a, const struct FM_OSDItem *b)
{
    return a->x < b->x + b->width && b->x < a->x + a->width &&
        a->y < b->y + b->height && b->y < a->y + a->height;
}

/* The frame's one image item, where stock places it whole and where no line
 * of stock's messages is over it; -1 otherwise. */
static int window_item(const struct FM_OSDCaptureFrame *frame)
{
    unsigned int index, line;
    int found = -1;
    for (index = 0; index < frame->count; ++index) {
        const struct FM_OSDItem *item = &frame->items[index];
        if (item->type != FM_OSD_IMAGE) continue;
        if (found >= 0 || !frame->pixels ||
            item->clip_left > item->x || item->clip_top > item->y ||
            item->clip_right < item->x + item->width ||
            item->clip_bottom < item->y + item->height) return -1;
        for (line = 0; line < frame->count; ++line) {
            const struct FM_OSDItem *text = &frame->items[line];
            if (text->type == FM_OSD_TEXT && overlaps(text, item)) return -1;
        }
        found = (int)index;
    }
    return found;
}

/* Both buffers go together, once the display reads neither. While Focal has
 * the display that is the next output frame, and no event brings another
 * step: a capture keeps its blackout until it ends, and its work may need the
 * memory. So it steps again, a tick later. The runtime's one delayed wake is
 * not used: another caller's would replace it. */
static void window_release_buffers(void)
{
    unsigned int i;
    for (i = 0; i < 2; ++i)
        if (window.buffers[i] && FM_Screen_scanningOut(window.buffers[i])) {
            if (!FM_FocalHost_givenToStock()) FM_FocalHost_schedule();
            return;
        }
    for (i = 0; i < 2; ++i) {
        x70_spare_memory_return_stock(window.buffers[i]);
        window.buffers[i] = 0;
    }
    window.width = window.height = 0;
    Focalized_stockWindowBytes = 0;
}

static int window_reserve(unsigned int width, unsigned int height)
{
    unsigned int i;
    if (window.buffers[0] && window.width == width && window.height == height) return 1;
    if (window.buffers[0] || window.refused) return 0;
    for (i = 0; i < 2; ++i) {
        window.buffers[i] = x70_spare_memory_borrow_stock(width * height * 4u, 64);
        if (window.buffers[i]) continue;
        x70_spare_memory_return_stock(window.buffers[0]);
        window.buffers[0] = 0;
        window.refused = 1;
        return 0;
    }
    window.width = width;
    window.height = height;
    Focalized_stockWindowBytes = 2u * width * height * 4u;
    return 1;
}

/* Take the window away and give the output back; the buffers follow once the
 * display has left them. */
static void window_hide(void)
{
    if (window.shown) {
        (void)FM_Screen_hide(window.session, WINDOW_LAYER);
        window.shown = 0;
        FM_FocalHost_changed();
    }
    if (window.session) FM_Screen_give(window.session);
    window.session = 0;
    window.index = -1;
    window.tried = 0;
    window_release_buffers();
}

/* Copy the item into the buffer the display is not reading and show that. */
static int window_show(const struct FM_OSDCaptureFrame *frame, int index)
{
    const struct FM_OSDItem *item = &frame->items[index];
    FM_ScreenLayer layer;
    unsigned int back;

    if (!item->width || !item->height || !item->source_width || !item->source_height ||
        item->pitch < item->source_width || item->x < 0 || item->y < 0) return 0;
    if (window.buffers[0] &&
        (window.width != item->width || window.height != item->height)) {
        if (window.shown) window_hide();
        window_release_buffers();
    }
    if (!window_reserve(item->width, item->height)) return 0;
    if (!window.session && !(window.session = FM_Screen_take(FM_SCREEN_LCD))) return 0;
    back = window.shown ? window.front ^ 1u : 0u;
    FM_ImageResample_nearest(window.buffers[back], item->width, item->width,
                             item->height, (const uint32_t *)(frame->pixels + item->source),
                             item->pitch, item->source_width, item->source_height);
    layer = (FM_ScreenLayer){.id = WINDOW_LAYER, .x = (uint32_t)item->x, .y = (uint32_t)item->y,
                             .width = item->width, .height = item->height, .opacity = 100};
    if (!FM_Screen_show(window.session, &layer, window.buffers[back])) return 0;
    window.front = back;
    return 1;
}

/* Whether the window may show: the LCD is the output, and nothing Focal
 * draws (a menu, Q, a banner) is over it. When Focal gives the display back
 * to stock (a half-press, playback), the screen's layers go with Focal's and
 * the panel keeps their pixels until stock's next update, so the window is
 * not taken away for that. */
static int window_wanted(void)
{
    FM_ScreenCapabilities capabilities;
    FM_ScreenOutputs outputs;
    return !Focalized_sessionOwnsScreen() && !Focal_bannersShownBesides(MESSAGE_BANNER) &&
        !FM_FocalHost_failed() && !FM_FocalHost_tearingDown() &&
        FM_Screen_capabilities(&capabilities) && capabilities.layers &&
        FM_Screen_outputs(&outputs) && outputs.active == FM_SCREEN_LCD;
}

static void window_step(void)
{
    const struct FM_OSDCaptureFrame *frame = stock_frame();
    int index = -1;

    if (!window.session && window.buffers[0]) window_release_buffers();
    if (frame && window_wanted()) index = window_item(frame);
    if (index < 0) {
        window.refused = 0;
        window_hide();
        return;
    }
    /* A copy that failed is not tried again for the same frame: Focal draws
     * it, and the window takes over from the next one. */
    if (frame->generation == window.tried) return;
    window.tried = frame->generation;
    if (!window_show(frame, index)) {
        const unsigned int tried = window.tried;
        window_hide();
        window.tried = tried;
        return;
    }
    if (!window.shown || window.index != index) FM_FocalHost_changed();
    window.shown = 1;
    window.index = index;
    window.generation = frame->generation;
}

void Focalized_stockDisplayRelease(void)
{
    window_hide();
    FM_OSDCapture_release();
}

void Focalized_stockDisplayStep(int wanted)
{
    const int held = FM_osdCaptureClient != 0;
    const struct FM_OSDCaptureFrame *before = FM_OSDCapture_frame();
    if (wanted && !held && !FM_FocalHost_tearingDown()) {
        if (Focalized_stockDisplayClaim()) FM_FocalHost_changed();
    } else if (!wanted && held) {
        FM_OSDCapture_release();
        FM_FocalHost_changed();
    }
    /* Under an open session the newest frame is kept for its close. */
    if (FM_OSDCapture_acquire() != before && !Focalized_sessionOwnsScreen())
        FM_FocalHost_changed();
    FM_OSDCapture_settleStock();
    window_step();
}

static struct x70_vector_color vector_color(struct FM_OSDColor color)
{
    return (struct x70_vector_color){color.r, color.g, color.b, color.a};
}

/* colors[0] over colors[1]. */
static Clay_Color solid_box(const struct FM_OSDItem *item)
{
    const struct FM_OSDColor over = item->colors[0], under = item->colors[1];
    const float a = over.a / 255.0f, b = under.a / 255.0f * (1.0f - a), out = a + b;
    if (out <= 0.0f) return (Clay_Color){0, 0, 0, 0};
    return (Clay_Color){(over.r * a + under.r * b) / out, (over.g * a + under.g * b) / out,
                        (over.b * a + under.b * b) / out, out * 255.0f};
}

static unsigned int paint_set(const struct FM_OSDItem *item, unsigned int generation)
{
    const struct x70_vector_paints paints = {
        vector_color(item->colors[0]), vector_color(item->colors[1]),
        vector_color(item->colors[2])};
    const unsigned int set = Focalized_stockPaintSet(&paints);
    /* Without its paints the artwork would draw in the wrong colors. */
    if (!set && incomplete_generation != generation) {
        incomplete_generation = generation;
        FM_FocalHost_changed();
    }
    return set;
}

/* Stock's places and sizes are screen pixels. */
static float laid_out(int pixels)
{
    return (float)pixels / FM_FocalHost_screenScale();
}

/* One item: a floating box at its place, cut to its clip rectangle. frame is
 * 0 for the boot bridge's items, which carry no images. */
static void stock_item(const struct FM_OSDCaptureFrame *frame, const struct FM_OSDItem *item,
                       unsigned int index, unsigned int generation)
{
    const int x = item->x, y = item->y, width = item->width, height = item->height;
    int left = x, top = y, right = x + width, bottom = y + height;
    int clipped;

    if (left < item->clip_left) left = item->clip_left;
    if (top < item->clip_top) top = item->clip_top;
    if (right > item->clip_right) right = item->clip_right;
    if (bottom > item->clip_bottom) bottom = item->clip_bottom;
    if (right <= left || bottom <= top) return;
    clipped = left != x || top != y || right != x + width || bottom != y + height;
    CLAY(FOCAL_IDI("stock-object", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(laid_out(right - left)),
                              CLAY_SIZING_FIXED(laid_out(bottom - top))}},
        .floating = {.offset = {laid_out(left), laid_out(top)},
                     .attachTo = CLAY_ATTACH_TO_PARENT},
        .clip = {.horizontal = (bool)clipped, .vertical = (bool)clipped},
    }) {
        const Clay_Sizing size = {CLAY_SIZING_FIXED(laid_out(width)),
                                  CLAY_SIZING_FIXED(laid_out(height))};
        const Clay_FloatingElementConfig place = {
            .offset = {laid_out(x - left), laid_out(y - top)},
            .attachTo = CLAY_ATTACH_TO_PARENT, .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT};
        if (item->type == FM_OSD_IMAGE) {
            const struct Focal_LayerGLImage image = {
                .pixels = frame && frame->pixels ? (const uint32_t *)(frame->pixels + item->source) : 0,
                .width = item->source_width,
                .height = item->source_height, .pitch = item->pitch, .revision = generation,
            };
            CLAY(FOCAL_IDI("stock-artwork", index), {
                .layout = {.sizing = size},
                .floating = place,
            }) {
                Focal_Image(FOCAL_IDI("stock-image", index), &image);
            }
        } else if (item->type == FM_OSD_SOLID) {
            CLAY(FOCAL_IDI("stock-artwork", index), {
                .layout = {.sizing = size},
                .floating = place,
                .backgroundColor = solid_box(item),
            }) {}
        } else {
            CLAY(FOCAL_IDI("stock-artwork", index), {
                .layout = {.sizing = size},
                .floating = place,
                .image = {.imageData = (void *)(uintptr_t)item->source},
                .userData = (void *)(uintptr_t)paint_set(item, generation),
                .backgroundColor = {0, 0, 0, 0},
            }) {}
        }
    }
}

static void bar(unsigned int id, int left, int top, int width, int height, Clay_Color color)
{
    CLAY(FOCAL_IDI("stock-cross", id), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(laid_out(width)), CLAY_SIZING_FIXED(laid_out(height))}},
        .floating = {.offset = {laid_out(left), laid_out(top)}, .attachTo = CLAY_ATTACH_TO_PARENT},
        .backgroundColor = color,
    }) {}
}

/* One center line of stock's cross: `stroke` pixels wide around half of
 * `doubled`. A box an odd number of pixels wide has its center on half a
 * pixel, and the line covers half of the pixel on each side. */
static void stroke_line(unsigned int id, int across, int start, int length, int doubled,
                        int stroke, Clay_Color color)
{
    const int soft = (doubled - stroke) & 1;
    const int first = (doubled - stroke - soft) / 2;
    int part;

    for (part = 0; part < (soft ? 3 : 1); ++part) {
        const int edge = soft && part != 1;
        const int at = !part ? first : part == 1 ? first + 1 : first + stroke;
        const int width = edge ? 1 : stroke - soft;
        Clay_Color ink = color;
        if (edge) ink.a *= 0.5f;
        if (!width) continue;
        if (across) bar(id + (unsigned int)part, start, at, length, width, ink);
        else bar(id + (unsigned int)part, at, start, width, length, ink);
    }
}

/* Stock strokes a cross's two center lines, each `stroke` pixels wide and
 * the box's full width or height. */
static void stock_cross(const struct FM_OSDCaptureCross *cross, unsigned int index)
{
    const Clay_Color color = {cross->red, cross->green, cross->blue, cross->alpha};

    if (!cross->stroke || cross->right <= cross->left || cross->bottom <= cross->top) return;
    stroke_line(6u * index, 1, cross->left, cross->right - cross->left,
                cross->top + cross->bottom, cross->stroke, color);
    stroke_line(6u * index + 3u, 0, cross->top, cross->bottom - cross->top,
                cross->left + cross->right, cross->stroke, color);
}

/* The boot bridge's indicators, drawn as stock's items are until stock's
 * first frame: the layer is the same, so stock's frame replaces them in
 * the show that drew them. */
static void native_items(unsigned int revision)
{
    unsigned int index, count = Focalized_recDisplayCount(&revision);
    for (index = 0; index < count && index < STOCK_ITEMS; ++index) {
        struct FM_OSDItem item;
        Focalized_recDisplayItem(index, &item);
        stock_item(0, &item, index, revision);
    }
}

static void stock_layer(struct stock_key key)
{
    const struct FM_OSDCaptureFrame *frame = stock_frame();
    unsigned int index;

    if (!frame) {
        if (key.native) native_items(key.generation);
        return;
    }
    for (index = 0; index < frame->count; ++index)
        if (frame->items[index].type != FM_OSD_TEXT && (int)index != key.windowed)
            stock_item(frame, &frame->items[index], index, key.generation);
    for (index = 0; index < frame->cross_count; ++index)
        stock_cross(&frame->crosses[index], index);
}
FOCAL_MEMOIZABLE(stock_layer, struct stock_key)

void Focalized_StockDisplay(void)
{
    FOCAL_COMPONENT(Focalized_StockDisplay) {
        const struct FM_OSDCaptureFrame *frame = stock_frame();
        struct stock_key key = {0, -1, 0};
        unsigned int revision = 0;

        Focalized_stockMessagesStep();
        if (frame) {
            key.generation = frame->generation;
            key.windowed = windowed_item(frame->generation);
        } else if (Focalized_recDisplayShown() && Focalized_recDisplayCount(&revision)) {
            key.generation = revision;
            key.native = 1;
        } else {
            return;
        }
        FOCAL_LAYER_MEMO(FOCAL_ID("stock-display"), stock_layer, &key,
                         .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                               CLAY_SIZING_GROW(0)}});
        Focalized_StockOverlays();
    }
}

/* Stock's messages ("NO MEMORY CARD") as one whole-screen banner: each line
 * in stock's color and font size, over the plate stock_layer draws with
 * stock's other artwork. The banner holds the UI task's copy of the lines,
 * taken from the acquired frame. */
/* Stock sets its lines at the font's own advances. The glyph cache takes this
 * many output pixels off each glyph for Focal's text, half on each side. */
#define MESSAGE_TRACKING (-X70_STOCK_FONT_TRACKING)

static char message_texts[FM_OSD_CAPTURE_TEXTS][FM_OSD_CAPTURE_TEXT_BYTES];
static struct FM_OSDItem message_items[FM_OSD_CAPTURE_TEXTS];
static unsigned int message_count, message_generation;
static int message_raised;

/* A line's words, spread over stock's box for it: the box is as wide as the
 * text stock drew, so the spaces come out as wide as stock's, which are wider
 * than the glyph cache's. */
static void message_line(const struct FM_OSDItem *item, const char *text, unsigned int index)
{
    const struct FM_OSDColor ink = item->colors[0];
    /* Stock condenses a line too long for its place. */
    const uint16_t font = item->source_width < item->source_height ? X70_FONT_CONDENSED(0,
        X70_FONT_CONDENSE_PERCENT(100u * item->source_width / item->source_height)) : 0;
    int start = 0, end;

    for (end = 0;; ++end) {
        if (text[end] && text[end] != ' ') continue;
        if (end > start)
            CLAY_TEXT(((Clay_String){.length = end - start, .chars = text + start}), CLAY_TEXT_CONFIG({
                .fontId = font, .fontSize = (uint16_t)(laid_out(item->source_height) + 0.5f),
                .letterSpacing = MESSAGE_TRACKING,
                .textColor = {ink.r, ink.g, ink.b, ink.a}, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        if (!text[end]) return;
        CLAY(FOCAL_IDI("stock-message-space", index * FM_OSD_CAPTURE_TEXT_BYTES + (unsigned int)end), {
            .layout = {.sizing = {.width = CLAY_SIZING_GROW(0)}}}) {}
        start = end + 1;
    }
}

static void stock_messages(const void *props)
{
    unsigned int index;

    (void)props;
    FOCAL_COMPONENT(Focalized_StockMessages) {
        const Clay_Dimensions size = Focal_screenSize();
        /* The lines belong to the shooting display. Stock draws none over its
         * menu, so none draw over an open session's menu, picker or Q (the
         * X-E2's MF guide, "FOCUS CHECK" and "INSTANT AF", is stock text that
         * stays up for seconds after the focus selector moves to M). The
         * banner stays raised for the shooting display after the session. */
        if (Focalized_sessionOwnsScreen()) return;
        /* Stock's places are screen coordinates: a screen-sized box holds
         * the lines. */
        CLAY(FOCAL_ID("stock-messages"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(size.width), CLAY_SIZING_FIXED(size.height)}},
        })
        for (index = 0; index < message_count; ++index) {
            const struct FM_OSDItem *item = &message_items[index];
            CLAY(FOCAL_IDI("stock-message", index), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(laid_out(item->width - MESSAGE_TRACKING)),
                                      CLAY_SIZING_FIXED(laid_out(item->height))},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .floating = {.offset = {laid_out(item->x + MESSAGE_TRACKING / 2), laid_out(item->y)},
                             .attachTo = CLAY_ATTACH_TO_PARENT},
            }) {
                message_line(item, message_texts[index], index);
            }
        }
    }
}

void Focalized_stockMessagesStep(void)
{
    const struct FM_OSDCaptureFrame *frame = stock_frame();
    unsigned int index, count = 0;

    if (frame) {
        if (frame->generation == message_generation && message_raised) return;
        for (index = 0; index < frame->count && count < FM_OSD_CAPTURE_TEXTS; ++index) {
            const struct FM_OSDItem *item = &frame->items[index];
            if (item->type != FM_OSD_TEXT) continue;
            message_items[count] = *item;
            memcpy(message_texts[count], frame->texts[item->source], FM_OSD_CAPTURE_TEXT_BYTES);
            ++count;
        }
        message_generation = frame->generation;
    }
    message_count = count;
    if (count) {
        const struct Focal_Banner banner = {
            .topic = "stock-messages", .placement = FOCAL_BANNER_SCREEN,
            .component = stock_messages, .props = &message_generation,
            .props_bytes = sizeof message_generation};
        message_raised = Focal_bannerRaise(&banner) == 0;
    } else if (message_raised) {
        Focal_bannerDismiss("stock-messages");
        message_raised = 0;
    }
}
