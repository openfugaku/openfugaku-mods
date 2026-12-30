#ifndef X70_CANVAS_NATIVE_INTERNAL_H
#define X70_CANVAS_NATIVE_INTERNAL_H
#include "x70_canvas.h"
#define X70_CANVAS_NATIVE_GLYPHS 128
#define X70_CANVAS_NATIVE_RESOURCES 64
#define X70_CANVAS_NATIVE_HELP_STYLE X70_CANVAS_TEXT_HELP
#define X70_CANVAS_NATIVE_HELP_WIDTH 620u /* 640 minus stock 20-pixel right cap */
/* Read-only view of the verified 92-byte stock packet. ui_presets.h uses
 * stock-build include paths; this private mod view preserves its offsets. */
struct native_canvas_packet {
    unsigned short type, reserved_02;
    unsigned int id;
    int value, style;
    short x,y;
    unsigned short unknown_14,unknown_16,width,height;
    short unknown_1c,unknown_1e;
    int horizontal_alignment,vertical_alignment;
    short clip_x,clip_y;
    unsigned short clip_width,clip_height,unknown_30,unknown_32;
    int unknown_34;
    unsigned short scale_x,scale_y;
    unsigned char attribute,reserved_3d[3];
    unsigned int primary_color,secondary_color,tertiary_color;
    unsigned short unknown_4c;
    int unknown_50;
    unsigned short unknown_54,unknown_56;
    int enabled;
};
typedef char native_packet_stride[sizeof(struct native_canvas_packet)==92 ? 1 : -1];
/* Stable resource/label owner and logical index recycle the UTF-16 buffer.
 * Native private glyph prefix is zero for ordinary text. No ASCII encoding. */
int x70_canvas_internal_native_text(unsigned int style, int x, int y,
    const char *text, unsigned short glyph, const void *owner, unsigned int index,
    enum x70_canvas_text_align align);
void x70_canvas_internal_native_flag(unsigned int flag);
#endif
