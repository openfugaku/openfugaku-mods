/* lib/osd-image on the X-Processor Pro 2.11 (README.md, "X-Processor Pro"): kind-2 OSD image
 * objects in the X-T20's object pool, as osd_image.c queues them on the X70.
 *
 * The X-T20 twins of the four ov48b calls, the display size, the output byte and the image
 * fields of the X-T20's 0xc0-byte object record are in xpro-lab
 * docs/research/firmware/xt20-overlay-pass.md (static; key instructions read back). Kind 2
 * takes the pixel pointer at +0x0c in the X-T20's handle creation, as on the X70. The pool
 * is reset at the top of every OSD pass, so callers queue on every pass (lib/menu's
 * screen-overlays pass or another render-pass hook). x70_osd_code_loaded is not provided on
 * this body. */
#include "x70mod.h"
#include "x70_osd_image.h"
#include "xpp_osd_image.h"

struct ov48b_resource_object;
struct ov48b_resource_object *ov48b_allocate_object(unsigned int bank);
void ov48b_append_object(unsigned int bank, struct ov48b_resource_object *object);
void ov48b_apply_palette_options(struct ov48b_resource_object *object);
void ov48b_apply_item_components(struct ov48b_resource_object *object);
unsigned int ov48b_display_width(void);
unsigned int ov48b_display_height(void);
extern volatile unsigned char osd_output_format;    /* 4 = HDMI 1920x1080 */

/* Kind-2 view of the X-T20 object record (0xc0 bytes; X70 offsets in osd_image.c). */
struct osd_image_object {
    void *next;                         /* +0x00 */
    int handle;                         /* +0x04 */
    unsigned int identifier;            /* +0x08 (cleared with the rest from here) */
    const void *pixels;                 /* +0x0c */
    unsigned char allocation_state;     /* +0x10 */
    unsigned char kind;                 /* +0x11 2 = 32-bit image */
    unsigned short scale_x, scale_y;    /* +0x12 percent */
    unsigned char reserved_16[0x0a];
    unsigned short width, height;       /* +0x20 image size */
    unsigned short stride;              /* +0x24 pixels per row, 0 = one row */
    unsigned short drawn_width, drawn_height; /* +0x26 */
    unsigned short reserved_2a;
    short x, y;                         /* +0x2c */
    unsigned short clip_x, clip_y, clip_width, clip_height; /* +0x30 */
    unsigned char reserved_38[2];
    unsigned short rotation_angle;      /* +0x3a */
    unsigned char reserved_3c;
    unsigned char object_rotation;      /* +0x3d */
    unsigned char reserved_3e[5];
    unsigned char option_primary;       /* +0x43 */
    unsigned char transform;            /* +0x44 transform skip bits */
    unsigned char bank;                 /* +0x45 */
    unsigned char components[12];       /* +0x46 */
    unsigned char reserved_52[0x6e];
};
_Static_assert(__builtin_offsetof(struct osd_image_object, kind) == 0x11, "X-T20 kind");
_Static_assert(__builtin_offsetof(struct osd_image_object, scale_x) == 0x12, "X-T20 scale");
_Static_assert(__builtin_offsetof(struct osd_image_object, width) == 0x20, "X-T20 size");
_Static_assert(__builtin_offsetof(struct osd_image_object, drawn_width) == 0x26, "X-T20 drawn size");
_Static_assert(__builtin_offsetof(struct osd_image_object, x) == 0x2c, "X-T20 position");
_Static_assert(__builtin_offsetof(struct osd_image_object, clip_x) == 0x30, "X-T20 clip");
_Static_assert(__builtin_offsetof(struct osd_image_object, rotation_angle) == 0x3a, "X-T20 rotation angle");
_Static_assert(__builtin_offsetof(struct osd_image_object, object_rotation) == 0x3d, "X-T20 object rotation");
_Static_assert(__builtin_offsetof(struct osd_image_object, transform) == 0x44, "X-T20 transform");
_Static_assert(__builtin_offsetof(struct osd_image_object, bank) == 0x45, "X-T20 bank");
_Static_assert(sizeof(struct osd_image_object) == 0xc0, "X-T20 object record");

#define OSD_IMAGE 2
#define OSD_POOL 1
#define OSD_NATIVE 0x0f                 /* keep x, y, w, h unscaled (HDMI still doubles) */
#define OSD_CANVAS 0x00                 /* use stock output scaling for canvas coordinates */
#define XPP_CANVAS_HEIGHT 480           /* native X-T20 OSD canvas height */
#define HDMI_FORMAT 4

static struct ov48b_resource_object *queue_image(unsigned int group, int x, int y, const void *pixels,
    unsigned int width, unsigned int height, unsigned int stride, unsigned int drawn_width,
    unsigned int drawn_height, unsigned char transform, enum xpp_osd_view_rotation view_rotation)
{
    struct osd_image_object *o;
    unsigned char *clear;
    unsigned int i;
    int old_x;
    unsigned short old_clip_x, old_clip_y, old_clip_width, old_clip_height;

    if (pixels == 0 || width == 0 || height == 0 || group > 19 ||
        (view_rotation != XPP_OSD_VIEW_ROTATION_0 &&
         view_rotation != XPP_OSD_VIEW_ROTATION_90 &&
         view_rotation != XPP_OSD_VIEW_ROTATION_270))
        return 0;
    o = (struct osd_image_object *)ov48b_allocate_object(OSD_POOL);
    if (o == 0)
        return 0;
    /* From +8 to the end, as the X70 library clears 0xd4 - 8 bytes. allocate returns the first
     * record whose state byte +0x10 is 2 and whose handle is 0 without marking it, so this
     * clear (state 0) is what keeps the next allocation in the pass from returning it again;
     * the pool reset at the top of the next pass sets 2 again. */
    clear = (unsigned char *)o + 8;
    for (i = 0; i < sizeof *o - 8; ++i) clear[i] = 0;
    o->kind = OSD_IMAGE;
    o->pixels = pixels;
    o->bank = (unsigned char)group;
    o->x = (short)x;
    o->y = (short)y;
    o->scale_x = 100;
    o->scale_y = 100;
    o->width = (unsigned short)width;
    o->height = (unsigned short)height;
    o->stride = (unsigned short)stride;
    o->drawn_width = (unsigned short)drawn_width;
    o->drawn_height = (unsigned short)drawn_height;
    if (osd_output_format == HDMI_FORMAT) {
        o->clip_width = 1920;
        o->clip_height = 1080;
    } else {
        o->clip_width = (unsigned short)ov48b_display_width();
        o->clip_height = (unsigned short)ov48b_display_height();
    }
    ov48b_apply_palette_options((struct ov48b_resource_object *)o);
    o->transform = transform;           /* after the palette call, which writes +0x44 */
    if (view_rotation != XPP_OSD_VIEW_ROTATION_0) {
        old_x = o->x;
        old_clip_x = o->clip_x;
        old_clip_y = o->clip_y;
        old_clip_width = o->clip_width;
        old_clip_height = o->clip_height;
        o->x = o->y;
        o->y = (short)(XPP_CANVAS_HEIGHT - (int)o->drawn_width - old_x);
        o->clip_x = old_clip_y;
        o->clip_y = (unsigned short)(XPP_CANVAS_HEIGHT - (int)old_clip_width - old_clip_x);
        o->clip_width = old_clip_height;
        o->clip_height = old_clip_width;
        o->rotation_angle = 270;
        o->object_rotation = 1;
    }
    ov48b_apply_item_components((struct ov48b_resource_object *)o);
    ov48b_append_object(OSD_POOL, (struct ov48b_resource_object *)o);
    return (struct ov48b_resource_object *)o;
}

struct ov48b_resource_object *x70_osd_image_in_group(unsigned int group, int x, int y, const void *pixels,
    unsigned int width, unsigned int height, unsigned int stride, unsigned int drawn_width,
    unsigned int drawn_height)
{
    return queue_image(group, x, y, pixels, width, height, stride, drawn_width, drawn_height,
                       OSD_NATIVE, XPP_OSD_VIEW_ROTATION_0);
}

struct ov48b_resource_object *xpp_osd_canvas_image_in_group(unsigned int group, int x, int y,
    const void *pixels, unsigned int width, unsigned int height, unsigned int stride,
    unsigned int drawn_width, unsigned int drawn_height, enum xpp_osd_view_rotation view_rotation)
{
    return queue_image(group, x, y, pixels, width, height, stride, drawn_width, drawn_height,
                       OSD_CANVAS, view_rotation);
}

void x70_osd_image_scaled(int x, int y, const void *pixels, unsigned int width, unsigned int height,
                          unsigned int stride, unsigned int drawn_width, unsigned int drawn_height)
{
    x70_osd_image_in_group(OSD_POOL, x, y, pixels, width, height, stride, drawn_width, drawn_height);
}

void x70_osd_image(int x, int y, const void *pixels, unsigned int width, unsigned int height,
                   unsigned int stride)
{
    x70_osd_image_scaled(x, y, pixels, width, height, stride, width, height);
}
