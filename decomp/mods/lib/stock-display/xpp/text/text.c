/* Stock's text object, type 0xd, copied from its custom-frame object and
 * drawn through osd_line_object_draw. The object holds the text's address. */
#include "x70mod.h"
#include "../../include/fm_stock_display_text.h"

enum {
    OBJECT_BYTES = 0x54, TEXT = 0x8, TYPE = 0xc, X = 0x10, Y = 0x12, OFFSET = 0x14, STYLE = 0x28,
    TYPE_TEXT = 0xd, SIZE = 30, ADVANCE = 17, SHADOW = 2, MARGIN = 4,
    WIDTH = 720, HEIGHT = 480,
    WHITE = 0xffffff, BLACK = 0, OPAQUE = 100,
};

struct Canvas {
    unsigned short unknown0, width, unknown4, height;
};

extern const struct Canvas osd_canvas;
extern const unsigned char osd_rectangle_template[];
extern void osd_line_object_draw(void *object);
extern int osd_rotation_get(void);
extern void osd_rotation_set(int degrees);

static void draw(const char *text, int x, int y, unsigned int color)
{
    unsigned int object[OBJECT_BYTES / 4], i;
    unsigned char *bytes = (unsigned char *)object;
    unsigned int *style = object + STYLE / 4;
    for (i = 0; i < OBJECT_BYTES; ++i) bytes[i] = osd_rectangle_template[i];
    bytes[TYPE] = TYPE_TEXT;
    object[TEXT / 4] = (unsigned int)text;
    *(short *)(bytes + X) = (short)x;
    *(short *)(bytes + Y) = (short)y;
    object[OFFSET / 4] = 0;
    style[0] = SIZE << 16;
    style[1] = style[2] = SIZE;
    style[3] = 0;
    style[4] = 0xf;
    style[5] = color << 8 | OPAQUE;
    osd_line_object_draw(object);
}

void FM_StockDisplay_text(const char *text, int center, int top)
{
    const int width = osd_canvas.width, height = osd_canvas.height, rotation = osd_rotation_get();
    int length = 0, x, y;
    if (!width || !height) return;
    while (text[length]) ++length;
    x = center * width / WIDTH - length * ADVANCE / 2;
    if (x < MARGIN) x = MARGIN;
    y = top * height / HEIGHT;
    if (rotation) osd_rotation_set(0); /* canvas coordinates */
    draw(text, x + SHADOW, y + SHADOW, BLACK);
    draw(text, x, y, WHITE);
    if (rotation) osd_rotation_set(rotation);
}
