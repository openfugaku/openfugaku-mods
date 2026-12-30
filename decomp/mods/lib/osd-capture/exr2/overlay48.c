/* EXR II: stock's shooting display is overlay48's retained VGLIB scene. At
 * the end of each of its updates, on stock's overlay task, the scene's
 * objects are translated into items to draw, and its render is skipped while
 * the client covers it. Everything here is a stock name and the overlay48
 * layout (ui/render/ov48b_state.h); each body supplies the names' addresses. */
#include <stddef.h>

#include "api.h"
#include "../include/fm_osd_capture.h"
#include "ui/render/ov48b_state.h"
#include "x70mod.h"
#include "../../resources/include/fm_overlay_geometry.h"
#include "../../screen/include/x70_compositor.h"
#include <string.h>

int ov48b_complete_display_update(void (*completion)(void));
int ov48b_queue_completion(void (*completion)(void));
int FM_OSDCapture_queueAnimation(void (*completion)(void));
int ov48b_display_width(void);
int ov48b_display_height(void);
void playback_post_event_41e9(int operation);

/* Banks 1 to 19 hold the scene's objects; bank 0 is not the display's. */
#define FIRST_BANK 1u
#define BANKS 20u
#define BANK_OBJECTS 128u
#define REDRAW_OPERATION 2
/* Draw-cache banks 2 to 4 are VGLIB shapes stock draws into its own OSD. */
#define SHAPE_FIRST_BANK 2u
#define SHAPE_BANKS 5u
#define SHAPE_CROSS_BANK 2u
/* Bank 4, style 0: a rectangle's outline, `palette` pixels wide and centered
 * on the box's edges. X-E2S single-point AF frame: box 324,204-396,276,
 * palette 2, white, drawn at x 323..396, y 203..276 (camera OSD buffer). */
#define SHAPE_OUTLINE_BANK 4u
#define SHAPE_OUTLINE_STYLE 0u
#define SHAPE_ENTRIES 60u

#define STATE_HDMI 4

enum stock_kind { KIND_TEXT = 1, KIND_IMAGE = 2, KIND_ARTWORK = 5, KIND_PLAIN_ARTWORK = 6 };
/* Stock's solid box (kind 5 artwork 0xff000000): two 20 x 24 rectangles,
 * the white placeholder's under the black one's, stretched to the object. */
#define SOLID_BOX_ARTWORK 0xff000000u

_Static_assert(sizeof(struct FM_OSDItem) == 40, "OSD items have no padding");
_Static_assert(sizeof(struct FM_OSDCaptureCross) == 14, "OSD crosses have no padding");

/* Test only: a nonzero mask keeps only the stock kinds whose bits it sets,
 * so a check can compare chosen kinds against stock's own frame, or (with
 * only a kind no object has) let stock draw. */
X70_SHARED volatile unsigned int FM_osdCaptureTestKinds;

static int kept(unsigned int kind)
{
    return !FM_osdCaptureTestKinds || (kind < 32u && (FM_osdCaptureTestKinds >> kind & 1u));
}

static struct FM_OSDColor color(const struct ov48b_resource_object *object, unsigned int group)
{
    const unsigned char *bytes = object->components_high_to_low[group];
    return (struct FM_OSDColor){bytes[0], bytes[1], bytes[2], bytes[3]};
}

/* Stock's UTF-16 line as UTF-8, whole or not at all; the rest of the
 * buffer is zeroed so frames compare by bytes. */
static int copy_text(const unsigned short *text, char *out)
{
    unsigned int length = 0, unit;

    memset(out, 0, FM_OSD_CAPTURE_TEXT_BYTES);
    for (; (unit = *text) != 0; ++text) {
        unsigned int code = unit, bytes = code < 0x80u ? 1u : code < 0x800u ? 2u : 3u;
        if (code >= 0xd800u && code < 0xe000u) return 0;
        if (length + bytes >= FM_OSD_CAPTURE_TEXT_BYTES) return 0;
        if (bytes == 1u) {
            out[length++] = (char)code;
        } else if (bytes == 2u) {
            out[length++] = (char)(0xc0u | code >> 6);
            out[length++] = (char)(0x80u | (code & 0x3fu));
        } else {
            out[length++] = (char)(0xe0u | code >> 12);
            out[length++] = (char)(0x80u | (code >> 6 & 0x3fu));
            out[length++] = (char)(0x80u | (code & 0x3fu));
        }
    }
    return length != 0;
}

/* A box in the output's pixels, as stock places it there: the viewfinder's
 * layout is 640 x 480 and its output is larger. `flags` are the object's own,
 * and say which sides already are in output pixels. */
static void to_output(int flags, short *x, short *y, unsigned short *width, unsigned short *height)
{
    float left = *x, top = *y;
    fm_overlay_transform_geometry(flags, &left, &top, width, height);
    *x = (short)left;
    *y = (short)top;
}

/* 1: translated, 0: nothing to draw, -1: a kind no client draws. */
static int translate(const struct ov48b_resource_object *object, struct FM_OSDItem *item,
                     struct FM_OSDCaptureFrame *frame, unsigned int *pixels_used)
{
    static const struct FM_OSDColor placeholders[3] = {
        {0, 0, 0, 255}, {255, 255, 255, 255}, {255, 0, 0, 255}};
    const unsigned int kind = object->kind;
    struct FM_OSDItem out = {0};

    if (kind != KIND_TEXT && kind != KIND_IMAGE && kind != KIND_ARTWORK &&
        kind != KIND_PLAIN_ARTWORK) return -1;
    if (!object->width || !object->height) return 0;
    out.x = object->x;
    out.y = object->y;
    out.width = object->width;
    out.height = object->height;
    to_output(object->option_secondary, &out.x, &out.y, &out.width, &out.height);
    out.tag = (unsigned char)kind;
    if (object->clip_width && object->clip_height) {
        unsigned short width = object->clip_width, height = object->clip_height;
        out.clip_left = (short)object->clip_x;
        out.clip_top = (short)object->clip_y;
        to_output(object->option_secondary, &out.clip_left, &out.clip_top, &width, &height);
        out.clip_right = (short)(out.clip_left + width);
        out.clip_bottom = (short)(out.clip_top + height);
    } else {
        out.clip_left = out.x;
        out.clip_top = out.y;
        out.clip_right = (short)(out.x + out.width);
        out.clip_bottom = (short)(out.y + out.height);
    }
    if (kind == KIND_TEXT) {
        if (!object->text || !object->text[0]) return 0;
        if (frame->text_count == FM_OSD_CAPTURE_TEXTS ||
            !copy_text(object->text, frame->texts[frame->text_count])) return -1;
        out.type = FM_OSD_TEXT;
        /* The font's cell; stock's rasterizer set the box's own width. */
        short left = 0, top = 0;
        out.source_width = object->palette_width;
        out.source_height = object->palette_height;
        to_output(object->option_secondary, &left, &top, &out.source_width, &out.source_height);
        out.source = frame->text_count++;
        out.colors[0] = color(object, 0);
        out.colors[1] = color(object, 1);
        out.colors[2] = color(object, 2);
    } else if (kind == KIND_IMAGE) {
        /* Stock redraws the surface in place on this task before its next
         * update (the histogram clears it, then plots): the client reads
         * the copy taken here, never a surface stock may be drawing. */
        const unsigned int *source = (const unsigned int *)object->text;
        const unsigned int width = object->source_offset_x, height = object->source_offset_y;
        unsigned int row;
        if (!source) return 0;
        if (width * height > frame->pixel_words - *pixels_used) return -1;
        for (row = 0; row < height; ++row)
            memcpy(frame->pixels + *pixels_used + row * width,
                   source + row * object->pitch, width * sizeof *source);
        out.type = FM_OSD_IMAGE;
        out.source = *pixels_used;
        out.source_width = (unsigned short)width;
        out.source_height = (unsigned short)height;
        out.pitch = (unsigned short)width;
        *pixels_used += width * height;
    } else {
        if (!object->identifier) return 0;
        out.colors[0] = color(object, 0);
        out.colors[1] = color(object, 1);
        out.colors[2] = color(object, 2);
        if (kind == KIND_ARTWORK && !out.colors[0].a && !out.colors[1].a && !out.colors[2].a)
            return 0;
        if (kind == KIND_ARTWORK && object->identifier == SOLID_BOX_ARTWORK) {
            out.type = FM_OSD_SOLID;
        } else {
            out.type = FM_OSD_ARTWORK;
            out.source = object->identifier;
            /* Kind 6 keeps the artwork's own paints. */
            if (kind == KIND_PLAIN_ARTWORK) {
                out.colors[0] = placeholders[0];
                out.colors[1] = placeholders[1];
                out.colors[2] = placeholders[2];
            }
        }
    }
    *item = out;
    return 1;
}

/* Stock's draw cache after its flush: banks 0 and 1 are hardware rectangles
 * that show over any surface; banks 2 to 4 are VGLIB shapes stock draws into
 * its own OSD (crosses, lines, rectangles), or
 * the layout's (placed). Crosses are
 * copied and outlines become items (outline_items); any other visible shape
 * makes the frame fall back. */
static int outline(unsigned int bank, const struct ov48b_cached_draw *draw)
{
    return bank == SHAPE_OUTLINE_BANK && draw->style == SHAPE_OUTLINE_STYLE && draw->palette &&
        draw->right > draw->left && draw->bottom > draw->top;
}

/* The shape's box in the output's pixels. Stock leaves its stroke alone. */
static struct ov48b_cached_draw placed(const struct ov48b_cached_draw *draw)
{
    struct ov48b_cached_draw out = *draw;
    unsigned short width = (unsigned short)(draw->right - draw->left);
    unsigned short height = (unsigned short)(draw->bottom - draw->top);
    to_output(draw->orientation, &out.left, &out.top, &width, &height);
    out.right = (short)(out.left + width);
    out.bottom = (short)(out.top + height);
    return out;
}

/* An outline's stroke is centered on the box's edges: one an odd number of
 * pixels wide covers half of the pixel on each side of it, two more rings
 * of four bars. The LCD's strokes are even; the viewfinder's AF frame is 3
 * wide. */
static unsigned int outline_room(const struct ov48b_cached_draw *draw)
{
    return draw->palette & 1u ? 12u : 4u;
}

static unsigned int outlines_room(void)
{
    unsigned int index, count = 0;
    for (index = 0; index < SHAPE_ENTRIES; ++index) {
        const struct ov48b_cached_draw *draw = &ov48b_old_draw_cache.banks[SHAPE_OUTLINE_BANK][index];
        if (draw->handle && outline(SHAPE_OUTLINE_BANK, draw)) count += outline_room(draw);
    }
    return count;
}

static struct FM_OSDItem bar(int x, int y, int width, int height, struct FM_OSDColor ink)
{
    struct FM_OSDItem out = {0};
    out.x = (short)x;
    out.y = (short)y;
    out.width = (unsigned short)width;
    out.height = (unsigned short)height;
    out.clip_left = out.x;
    out.clip_top = out.y;
    out.clip_right = (short)(x + width);
    out.clip_bottom = (short)(y + height);
    out.type = FM_OSD_SOLID;
    out.tag = SHAPE_OUTLINE_BANK;
    out.colors[0] = ink;
    return out;
}

/* Four bars `stroke` pixels wide inside the box `inset` pixels in from the
 * shape's: top and bottom across the full width, the sides between. */
static unsigned int ring(struct FM_OSDItem *items, const struct ov48b_cached_draw *draw,
                         int inset, int stroke, struct FM_OSDColor ink)
{
    const int left = draw->left + inset, top = draw->top + inset;
    const int width = draw->right - inset - left, bottom = draw->bottom - inset - stroke;
    unsigned int count = 0;

    if (stroke <= 0 || width <= 0 || bottom < top) return 0;
    items[count++] = bar(left, top, width, stroke, ink);
    items[count++] = bar(left, bottom, width, stroke, ink);
    if (bottom > top + stroke) {
        items[count++] = bar(left, top + stroke, stroke, bottom - top - stroke, ink);
        items[count++] = bar(left + width - stroke, top + stroke, stroke, bottom - top - stroke, ink);
    }
    return count;
}

/* The outlines' bars. At most `room` items; *more is set when an outline did
 * not fit. */
static unsigned int outline_items(struct FM_OSDItem *items, unsigned int room, unsigned int *more)
{
    unsigned int index, count = 0;
    for (index = 0; index < SHAPE_ENTRIES; ++index) {
        const struct ov48b_cached_draw *cached = &ov48b_old_draw_cache.banks[SHAPE_OUTLINE_BANK][index];
        struct ov48b_cached_draw shape;
        struct FM_OSDColor ink;
        int stroke, half, soft;
        if (!cached->handle || !outline(SHAPE_OUTLINE_BANK, cached)) continue;
        soft = cached->palette & 1;
        if (count + outline_room(cached) > room) {
            *more = 1;
            break;
        }
        shape = placed(cached);
        stroke = shape.palette - soft;
        half = stroke / 2;
        ink = (struct FM_OSDColor){shape.red, shape.green, shape.blue, shape.alpha};
        count += ring(items + count, &shape, -half, stroke, ink);
        if (soft) {
            ink.a = (unsigned char)((ink.a + 1u) / 2u);
            count += ring(items + count, &shape, -half - 1, 1, ink);
            count += ring(items + count, &shape, half, 1, ink);
        }
    }
    return count;
}

static unsigned int copy_crosses(struct FM_OSDCaptureFrame *frame)
{
    unsigned int bank, index, count = 0, fallback = 0;

    for (bank = SHAPE_FIRST_BANK; bank < SHAPE_BANKS; ++bank) {
        for (index = 0; index < SHAPE_ENTRIES; ++index) {
            const struct ov48b_cached_draw *draw = &ov48b_old_draw_cache.banks[bank][index];
            struct ov48b_cached_draw shape;
            if (!draw->handle || outline(bank, draw)) continue;
            if (bank != SHAPE_CROSS_BANK || count == FM_OSD_CAPTURE_CROSSES) {
                fallback = 1;
                continue;
            }
            shape = placed(draw);
            frame->crosses[count++] = (struct FM_OSDCaptureCross){
                shape.left, shape.top, shape.right, shape.bottom, shape.palette,
                shape.red, shape.green, shape.blue, shape.alpha};
        }
    }
    frame->cross_count = count;
    return fallback;
}

/* The pixels of the images count_objects counts. */
static unsigned int count_image_words(void)
{
    unsigned int bank, words = 0;

    for (bank = FIRST_BANK; bank < BANKS; ++bank) {
        const struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
        unsigned int listed;
        for (listed = 0; object && listed < BANK_OBJECTS; ++listed, object = object->next)
            if (object->kind == KIND_IMAGE && object->text && kept(object->kind))
                words += (unsigned int)object->source_offset_x * object->source_offset_y;
    }
    return words;
}

/* Stock's objects in its drawing order: it draws its groups from the
 * highest down (vglib_groups_find_matching walks heads 23 to 0), so a lower
 * bank covers a higher one, and a later item is drawn over an earlier. */
static unsigned int count_objects(void)
{
    unsigned int bank, count = 0;

    for (bank = FIRST_BANK; bank < BANKS; ++bank) {
        const struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
        unsigned int listed;
        for (listed = 0; object && listed < BANK_OBJECTS; ++listed, object = object->next)
            if (kept(object->kind)) ++count;
    }
    return count;
}

static int capture(const struct FM_OSDCaptureClient *client)
{
    /* The animation path walks the lists without VGLIB's lock: another task
     * may add objects between the count and the copy, which then falls back
     * rather than writing past the room the count bought. */
    const unsigned int outlines = outlines_room(), room = count_objects() + outlines;
    unsigned int bank, output = 0, fallback = 0, pixels_used = 0;
    struct FM_OSDCaptureFrame *frame = FM_OSDCapture_writeFrame(room);
    const unsigned int image_words = count_image_words();

    (void)client;
    if (!frame) {
        /* No room for this frame: publish an empty fallback in the slot as
         * it is, so stock draws. */
        frame = FM_OSDCapture_writeFrame(0);
        frame->count = 0;
        frame->fallback = 1;
        frame->cross_count = 0;
        frame->text_count = 0;
        return FM_OSDCapture_publish();
    }
    frame->text_count = 0;
    /* Without room for the images' copies, stock draws. */
    if (image_words && !FM_OSDCapture_writePixels(image_words)) fallback = 1;
    frame->width = (unsigned int)ov48b_display_width();
    frame->height = (unsigned int)ov48b_display_height();
    /* Stock doubles its layout for HDMI and reports no size for it. */
    if (ov48b_updates.requested_state == STATE_HDMI) fallback = 1;
    for (bank = BANKS - 1u; bank >= FIRST_BANK; --bank) {
        const struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
        unsigned int listed;
        for (listed = 0; object && listed < BANK_OBJECTS; ++listed, object = object->next) {
            int result;
            if (!kept(object->kind)) continue;
            if (output == room - outlines) {
                fallback = 1;
                break;
            }
            result = translate(object, &frame->items[output], frame, &pixels_used);
            if (result > 0) ++output;
            else if (result < 0) fallback = 1;
        }
        if (object) fallback = 1;
    }
    /* Drawn over the objects, as stock draws its shapes after them. */
    output += outline_items(&frame->items[output], room - output, &fallback);
    frame->count = output;
    frame->fallback = fallback | copy_crosses(frame);
    return FM_OSDCapture_publish();
}

/* While the client covers stock's display, stock's redraw of its retained
 * scene (VGLIB's scheduled render, 37 to 48 ms) is skipped: the scene's
 * objects are still created and updated, only not rasterized. The first
 * update the client does not cover renders the scene again. */
static volatile unsigned int render_owed, redraw_posted, render_skipped;

int FM_OSDCapture_stockRenderSkipped(void) { return render_skipped != 0; }

static void skip_stock_render(const struct FM_OSDCaptureClient *client)
{
    render_skipped = client && client->covers_stock(FM_OSDCapture_newest());
    if (render_skipped) {
        if (ov48b_updates.queued) render_owed = 1;
        ov48b_updates.queued = 0;
        /* A posted redraw that arrives while covered leaves the debt owed;
         * the next uncover posts again. */
        redraw_posted = 0;
        return;
    }
    if (render_owed) {
        ov48b_updates.queued = 1;
        render_owed = 0;
        redraw_posted = 0;
    }
}

/* Client task: a skipped render is owed once the client stops covering
 * stock's display; post stock's redraw so its next update renders, even when
 * nothing on it changes. */
void FM_OSDCapture_settleStock(void)
{
    const struct FM_OSDCaptureClient *client = FM_osdCaptureClient;

    if (!render_owed || (client && client->covers_stock(FM_OSDCapture_frame()))) return;
    if (__sync_bool_compare_and_swap(&redraw_posted, 0, 1))
        playback_post_event_41e9(REDRAW_OPERATION);
}

/* The client of the display update that is running, and whether its capture
 * differs from the last. Stock's overlay task runs one update at a time. */
static const struct FM_OSDCaptureClient *update_client;
static int update_changed;

/* Stock's first step of an update, once it holds VGLIB's lock: from here to
 * the update's end its scene is half-built. */
static void update_begins(void)
{
    x70_compositor_stock_scene(1);
    ov48b_update_bitmap_object();
}
FM_HOOK_CALL(ov48b_complete_display_update, ov48b_update_bitmap_object, 1, update_begins);

/* Stock's step after it flushes its draw cache. Its shapes (the focus
 * frame's rectangles, the center cross) are not in the object lists, and are
 * drawn whether stock or the client draws the objects, so the scene is
 * captured here, with the shapes in place. */
static void update_drawn(int width, int height)
{
    if (update_client) update_changed = capture(update_client);
    skip_stock_render(update_client);
    ov48b_set_geometry_size(width, height);
}
FM_HOOK_CALL(ov48b_complete_display_update, ov48b_set_geometry_size, 1, update_drawn);

static int capture_display_update(void (*completion)(void))
{
    int result;

    update_client = FM_OSDCapture_begin();
    update_changed = 0;
    result = FM_STOCK(ov48b_complete_display_update)(completion);
    x70_compositor_stock_scene(0);
    if (update_client) {
        FM_OSDCapture_end();
        if (update_changed) update_client->changed();
    }
    return result;
}
FM_HOOK_ENTRY(ov48b_complete_display_update, capture_display_update);

/* Stock's animation step (overlay event 0x8000, ov48b_run_animation_update)
 * advances the scene and queues a render without a display update. Its
 * render request is captured and skipped the same way. */
int FM_OSDCapture_queueAnimation(void (*completion)(void))
{
    const struct FM_OSDCaptureClient *client = FM_OSDCapture_begin();
    int changed = 0, status;

    if (client) changed = capture(client);
    skip_stock_render(client);
    status = ov48b_queue_completion(completion);
    if (client) {
        FM_OSDCapture_end();
        if (changed) client->changed();
    }
    return status;
}
FM_HOOK_CALL(ov48b_run_animation_update, ov48b_queue_completion, 1, FM_OSDCapture_queueAnimation);
