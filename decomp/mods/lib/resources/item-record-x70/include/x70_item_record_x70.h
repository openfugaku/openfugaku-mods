/* X70-family stock resource item record, as read by overlay_draw_resource_item
 * (x70-110 0x019cb708). Same layout and field types as the decomp's
 * struct item_019c (app/ui/menus/ui_drawing.h), named for lib-resources.
 * Field evidence is the stock load in that body, or for value, which the
 * drawer does not read, the store in overlay_initialize_resource_item
 * (0x019cb8b8): */
#ifndef X70_ITEM_RECORD_H
#define X70_ITEM_RECORD_H

struct x70_item_record {
    unsigned char unknown_00[4];
    unsigned int id;                    /* 0x04 ldr    0x019cb7b0 */
    unsigned char unknown_08[4];
    unsigned int value;                 /* 0x0c str    0x019cb8e4 */
    short x;                            /* 0x10 ldrsh  0x019cb7a8 */
    short y;                            /* 0x12 ldrsh  0x019cb7ac */
    unsigned char unknown_14[4];
    unsigned short width;               /* 0x18 ldrh   0x019cb790 */
    unsigned short height;              /* 0x1a ldrh   0x019cb79c */
    unsigned char unknown_1c[4];
    int halign;                         /* 0x20 ldr    0x019cb7c0 */
    int valign;                         /* 0x24 ldr    0x019cb80c */
    short clip_x;                       /* 0x28 ldrsh  0x019cb72c */
    short clip_y;                       /* 0x2a ldrsh  0x019cb730 */
    unsigned short clip_w;              /* 0x2c ldrh   0x019cb734 */
    unsigned short clip_h;              /* 0x2e ldrh   0x019cb738 */
    unsigned char unknown_30[8];
    unsigned short scale_x;             /* 0x38 ldrh   0x019cb7c8 */
    unsigned short scale_y;             /* 0x3a ldrh   0x019cb7d0 */
    unsigned char font;                 /* 0x3c ldrb   0x019cb750 */
    unsigned char unknown_3d[0x23];
    int fg;                             /* 0x60 ldr    0x019cb760 */
    unsigned char fg_alpha;             /* 0x64 ldrb   0x019cb770 */
    int bg;                             /* 0x68 ldr    0x019cb778 */
    unsigned char bg_alpha;             /* 0x6c ldrb   0x019cb788 */
    int bracket;                        /* 0x70 ldr    0x019cb740 */
};

/* fg/bg value that keeps the current palette color: cmp r0,#0xaa at
 * 0x019cb764 and 0x019cb77c. */
#define X70_ITEM_RECORD_NO_COLOR 0xaa

/* The choice carousel's stock ISO caption, whose catalog position anchors a
 * mod caption: CONTROL RING SETTING (menu 0xac, records 0xa84730) row key 2,
 * word 3 (0xa8475c); catalog x 380, y 240. */
#define X70_CAROUSEL_CAPTION 0x989

#define X70_ITEM_RECORD_FIELD(field, offset) \
    _Static_assert(__builtin_offsetof(struct x70_item_record, field) == (offset), \
                   "x70_item_record." #field)
X70_ITEM_RECORD_FIELD(id, 0x04);
X70_ITEM_RECORD_FIELD(x, 0x10);
X70_ITEM_RECORD_FIELD(y, 0x12);
X70_ITEM_RECORD_FIELD(width, 0x18);
X70_ITEM_RECORD_FIELD(height, 0x1a);
X70_ITEM_RECORD_FIELD(halign, 0x20);
X70_ITEM_RECORD_FIELD(clip_x, 0x28);
X70_ITEM_RECORD_FIELD(clip_y, 0x2a);
X70_ITEM_RECORD_FIELD(clip_w, 0x2c);
X70_ITEM_RECORD_FIELD(clip_h, 0x2e);
X70_ITEM_RECORD_FIELD(scale_x, 0x38);
X70_ITEM_RECORD_FIELD(scale_y, 0x3a);
X70_ITEM_RECORD_FIELD(font, 0x3c);
X70_ITEM_RECORD_FIELD(fg, 0x60);
X70_ITEM_RECORD_FIELD(fg_alpha, 0x64);
X70_ITEM_RECORD_FIELD(bg, 0x68);
X70_ITEM_RECORD_FIELD(bg_alpha, 0x6c);
X70_ITEM_RECORD_FIELD(bracket, 0x70);
X70_ITEM_RECORD_FIELD(value, 0x0c);
X70_ITEM_RECORD_FIELD(valign, 0x24);
#undef X70_ITEM_RECORD_FIELD
/* The choice carousel clears its item with memset(item, 0, 0x74)
 * (overlay_draw_choice_carousel, mov r2,#0x74 at 0x01a05a4c). */
_Static_assert(sizeof(struct x70_item_record) == 0x74, "x70_item_record size");
/* The stock item initializer remains the stock call on this body. */
struct item_019c;
void overlay_initialize_resource_item(struct item_019c *item);
#define x70_item_record_initialize(item) \
    overlay_initialize_resource_item((struct item_019c *)(item))

#endif
