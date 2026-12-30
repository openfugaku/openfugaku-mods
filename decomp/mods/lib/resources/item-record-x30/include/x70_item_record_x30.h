/* X30 1.03 stock resource item record, as read by overlay_draw_resource_item
 * (x30-103 overlay47 0x019eb744; X70 counterpart 0x019cb708, same
 * instruction sequence). The record is 4 bytes shorter at its start than
 * X70's, so every field lib-resources uses sits 4 bytes lower, and its
 * "keep color" sentinel is 0xa4. X100T 1.11 uses the same record: its drawer
 * (overlay48 0x019ab788) matches 92% of the X70 drawer's field loads at these
 * -4 offsets (5% at X70's) and compares against 0xa4 at 0x019ab7e4.
 * Field evidence is the X30 stock load: */
#ifndef X70_ITEM_RECORD_H
#define X70_ITEM_RECORD_H

struct x70_item_record {
    unsigned int id;                    /* 0x00 ldr    0x019eb7ec */
    unsigned char unknown_04[4];
    unsigned int value;                 /* 0x08: X70 0x0c initializer word, shifted -4 */
    short x;                            /* 0x0c ldrsh  0x019eb7e4 */
    short y;                            /* 0x0e ldrsh  0x019eb7e8 */
    unsigned char unknown_10[4];
    unsigned short width;               /* 0x14 ldrh   0x019eb7cc */
    unsigned short height;              /* 0x16 ldrh   0x019eb7d8 */
    unsigned char unknown_18[4];
    int halign;                         /* 0x1c ldr    0x019eb7fc */
    int valign;                         /* 0x20 ldr    0x019eb848 */
    short clip_x;                       /* 0x24 ldrsh  0x019eb768 */
    short clip_y;                       /* 0x26 ldrsh  0x019eb76c */
    unsigned short clip_w;              /* 0x28 ldrh   0x019eb770 */
    unsigned short clip_h;              /* 0x2a ldrh   0x019eb774 */
    unsigned char unknown_2c[8];
    unsigned short scale_x;             /* 0x34 ldrh   0x019eb804 */
    unsigned short scale_y;             /* 0x36 ldrh   0x019eb80c */
    unsigned char font;                 /* 0x38 ldrb   0x019eb78c */
    unsigned char unknown_39[0x23];
    int fg;                             /* 0x5c ldr    0x019eb79c */
    unsigned char fg_alpha;             /* 0x60 ldrb   0x019eb7ac */
    int bg;                             /* 0x64 ldr    0x019eb7b4 */
    unsigned char bg_alpha;             /* 0x68 ldrb   0x019eb7c4 */
    int bracket;                        /* 0x6c ldr    0x019eb77c */
};

/* fg/bg value that keeps the current palette color: cmp r0,#0xa4 at
 * 0x019eb7a0 and 0x019eb7b8 (X70: 0xaa). */
#define X70_ITEM_RECORD_NO_COLOR 0xa4

/* The choice carousel's stock ISO caption: CONTROL RING SETTING (menu 0x9e,
 * records 0xa94c74) row key 2, word 3 (0xa94ca0). Its catalog dimensions
 * (380, 240, 30, 36, 48) equal X70 0x989's, so the X70 offsets hold. */
#define X70_CAROUSEL_CAPTION 0x956

#define X70_ITEM_RECORD_FIELD(field, offset) \
    _Static_assert(__builtin_offsetof(struct x70_item_record, field) == (offset), \
                   "x70_item_record." #field)
X70_ITEM_RECORD_FIELD(id, 0x00);
X70_ITEM_RECORD_FIELD(x, 0x0c);
X70_ITEM_RECORD_FIELD(y, 0x0e);
X70_ITEM_RECORD_FIELD(width, 0x14);
X70_ITEM_RECORD_FIELD(height, 0x16);
X70_ITEM_RECORD_FIELD(halign, 0x1c);
X70_ITEM_RECORD_FIELD(clip_x, 0x24);
X70_ITEM_RECORD_FIELD(clip_y, 0x26);
X70_ITEM_RECORD_FIELD(clip_w, 0x28);
X70_ITEM_RECORD_FIELD(clip_h, 0x2a);
X70_ITEM_RECORD_FIELD(scale_x, 0x34);
X70_ITEM_RECORD_FIELD(scale_y, 0x36);
X70_ITEM_RECORD_FIELD(font, 0x38);
X70_ITEM_RECORD_FIELD(fg, 0x5c);
X70_ITEM_RECORD_FIELD(fg_alpha, 0x60);
X70_ITEM_RECORD_FIELD(bg, 0x64);
X70_ITEM_RECORD_FIELD(bg_alpha, 0x68);
X70_ITEM_RECORD_FIELD(bracket, 0x6c);
X70_ITEM_RECORD_FIELD(value, 0x08);
X70_ITEM_RECORD_FIELD(valign, 0x20);
/* This body's stock initializer is inlined: every word zero, then the
 * X70 initializer's value word (X70 0x0c → here 0x08). */
static inline __attribute__((always_inline))
void x70_item_record_initialize(struct x70_item_record *item)
{
    *item = (struct x70_item_record){0};
    item->value = 0xe;
}
#undef X70_ITEM_RECORD_FIELD
/* The choice carousel clears its item with memset(item, 0, 0x70)
 * (overlay47 0x01a33dd4, mov r2,#0x70 at 0x01a33eb4; X70: 0x74). */
_Static_assert(sizeof(struct x70_item_record) == 0x70, "x70_item_record size");

#endif
