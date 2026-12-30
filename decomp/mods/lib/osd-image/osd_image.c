/* lib/osd-image: kind-2 OSD image objects (README.md). Moved from
 * snap-focus graphics.c.
 *
 * Every shape is a kind-2 OSD image object (32-bit A,B,G,R pixels, the
 * format the stock histogram uses for resource 0xfd000000) from the layer-1
 * pool. Objects use transform mode 0x0f (no 640->720 resampling in
 * ov48b_transform_geometry), so coordinates and bitmaps are 720x480 LCD
 * pixels.
 *
 * api.h declares ov48b_allocate_object (0x1b3845c), ov48b_apply_palette_options
 * (0x1b387c0), ov48b_apply_item_components (0x1b38848), ov48b_append_object
 * (0x1b383b0), ov48b_display_width/height and fill_bytes (0x9bf874). */
#include "api.h"
#include "x70mod.h"
#include "x70_osd_image.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

/* 0xca4194 (also ov48u_output_aspect): 4 = HDMI 1920x1080 OSD, as the
 * requested-state test of ov48b_draw_grid_text. */
extern int output_format;

/* Kind-2 (image) view of struct ov48b_resource_object (0xd4 bytes;
 * its member names in brackets). */
struct osd_image_object {
    void *next;                     /* +0x00 */
    int handle;                     /* +0x04 */
    unsigned int identifier;        /* +0x08 (zeroed with the rest from here) */
    const void *pixels;             /* +0x0c [text] */
    int allocation_state;           /* +0x10 */
    unsigned int kind;              /* +0x14 2 = 32-bit image */
    unsigned short scale_x, scale_y; /* +0x18 percent */
    unsigned char reserved_1c[8];   /* +0x1c [palette_width/height, advance] */
    unsigned short width, height;   /* +0x24 [source_offset_x/y] image size */
    unsigned short stride;          /* +0x28 [pitch] pixels per row, 0 = one row */
    unsigned short drawn_width, drawn_height; /* +0x2a [width, height] */
    unsigned short reserved_2e;
    short x, y;                     /* +0x30 */
    unsigned short clip_x, clip_y, clip_width, clip_height; /* +0x34 */
    unsigned char reserved_3c[0x18];
    unsigned char option_primary;   /* +0x54 */
    unsigned char transform;        /* +0x55 [option_secondary]: ov48b_transform_geometry skip bits */
    unsigned char bank;             /* +0x56 */
};
typedef char osd_image_object_layout[__builtin_offsetof(struct osd_image_object, bank) == 0x56 ? 1 : -1];

#define OSD_IMAGE 2
#define OSD_POOL 1
#define OSD_NATIVE 0x0f                 /* keep x, y, w, h unscaled (HDMI still doubles) */
#define OSD_OBJECT_CLEAR 0xcc           /* bytes from +8, as the patch */
#define HDMI_FORMAT 4
struct ov48b_resource_object *x70_osd_image_in_group(unsigned int group,int x, int y, const void *pixels, unsigned int width, unsigned int height,
                   unsigned int stride, unsigned int drawn_width, unsigned int drawn_height)
{
    struct osd_image_object *o;

    if (pixels == 0 || width == 0 || height == 0 || group>19)
        return 0;
    o = (struct osd_image_object *)ov48b_allocate_object(OSD_POOL);
    if (o == 0)
        return 0;
    fill_bytes((unsigned char *)o + 8, 0, OSD_OBJECT_CLEAR);
    o->kind = OSD_IMAGE;
    o->pixels = pixels;
    o->bank = group;
    o->x = (short)x;
    o->y = (short)y;
    o->scale_x = 100;
    o->scale_y = 100;
    o->width = (unsigned short)width;
    o->height = (unsigned short)height;
    o->stride = (unsigned short)stride;
    o->drawn_width = (unsigned short)drawn_width;
    o->drawn_height = (unsigned short)drawn_height;
    if (READ(output_format) == HDMI_FORMAT) {
        o->clip_width = 1920;
        o->clip_height = 1080;
    } else {
        o->clip_width = (unsigned short)ov48b_display_width();
        o->clip_height = (unsigned short)ov48b_display_height();
    }
    ov48b_apply_palette_options((struct ov48b_resource_object *)o);
    o->transform = OSD_NATIVE;              /* after the layout: no 640->720 resampling */
    ov48b_apply_item_components((struct ov48b_colored_item *)o);
    ov48b_append_object(OSD_POOL, (struct ov48b_resource_object *)o);
    return (struct ov48b_resource_object *)o;
}

void x70_osd_image_scaled(int x,int y,const void *pixels,unsigned int width,unsigned int height,
                          unsigned int stride,unsigned int drawn_width,unsigned int drawn_height)
{
    x70_osd_image_in_group(OSD_POOL,x,y,pixels,width,height,stride,drawn_width,drawn_height);
}

void x70_osd_image(int x,int y,const void *pixels,unsigned int width,unsigned int height,unsigned int stride)
{
    x70_osd_image_scaled(x,y,pixels,width,height,stride,width,height);
}
