/* One plate and one stock text object per line, submitted in the overlay pass.
 * It only queues objects: nothing waits, posts or allocates, so a shot is not
 * disturbed. */
#include <string.h>
#include "x70mod.h"
#include "../../../include/fm_shooting_text.h"

extern volatile unsigned char ui_mode, menu_open;
extern const unsigned short osd_canvas[];       /* [1] width, [3] height */
extern const unsigned char osd_rectangle_template[];
extern void osd_line_object_draw(void *object);
extern void osd_measure_text(unsigned int resource, const char *text, unsigned int encoding,
                             unsigned int height, unsigned int width, unsigned short *advance);
/* menu/screen-overlays; its header is lib/menu's, which draws with this library. */
extern int x70_screen_overlay_register_feature(void (*draw)(void), unsigned int feature);
extern int osd_rotation_get(void);
extern void osd_rotation_set(int degrees);

enum { MODE_REC = 3, TEXT_OBJECT = 0xd, FONT = 30, MARGIN = 10, PLATE_PERCENT = 63, WHITE = 0xffffff00,
       BAND_TOP = 380, BAND_HEIGHT = 48, BAND_TEXT = 387, BAND_LEFT = 24, BAND_PERCENT = 100, BAR_HEIGHT = 3 }; /* of 480 */

/* The stock line object; fields named as osd_line_object_draw reads them. */
struct object {
    unsigned int words_0[2];
    const char *text;                           /* +0x08 */
    unsigned int type;                          /* +0x0c, its low byte */
    short x, y, dx, dy, width, height;          /* +0x10 */
    unsigned int words_1c[3];
    unsigned int style[5];                      /* +0x28 */
    unsigned int color;                         /* +0x3c: alpha in percent, then BGR */
    unsigned int words_40[4];
    unsigned int own;                           /* +0x50: never drawn by reusing an earlier object */
};
_Static_assert(sizeof(struct object) == 0x54, "stock object size");

int FM_ShootingText_visible(void) { return ui_mode == MODE_REC && !menu_open; }

static void submit(struct object *o, int x, int y, int width, int height)
{
    o->x = (short)x;
    o->y = (short)y;
    o->dx = o->dy = 0;
    o->width = (short)width;
    o->height = (short)height;
    osd_line_object_draw(o);
}

static void rectangle(int x, int y, int width, int height, unsigned int color)
{
    struct object o;
    memcpy(&o, osd_rectangle_template, sizeof o);
    o.color = color;
    submit(&o, x, y, width, height);
}

static void letters(int x, int y, const char *text)
{
    struct object o;
    memcpy(&o, osd_rectangle_template, sizeof o);
    o.type = (o.type & ~0xffu) | TEXT_OBJECT;
    o.text = text;
    o.style[0] = FONT << 16;
    o.style[1] = o.style[2] = FONT;
    o.style[3] = 0;
    o.style[4] = 0xf;
    o.color = WHITE | 100;
    /* Stock reuses a text object of the same words, place and size, without comparing the canvas it was made for: as
     * playback opens, that is a 1920 x 1080 one, and its text stayed large and out of place on the 720 x 480 screen. */
    o.own = 1;
    submit(&o, x, y, 0, 0);
}

void FM_ShootingText_line(int y, const char *text)
{
    unsigned short advance = 0;
    int canvas = osd_canvas[1], left, rotation;
    if (!text[0] || !canvas) return;
    osd_measure_text(0, text, 0, FONT, FONT, &advance);
    left = (canvas - advance) / 2;
    y = y * osd_canvas[3] / 480;
    rotation = osd_rotation_get();
    if (rotation) osd_rotation_set(0);          /* canvas coordinates */
    rectangle(left - MARGIN, y, advance + 2 * MARGIN, FONT + 8, PLATE_PERCENT);
    letters(left, y + 3, text);
    if (rotation) osd_rotation_set(rotation);
}

void FM_ShootingText_band(const char *text, unsigned int done, unsigned int of)
{
    const int width = osd_canvas[1], height = osd_canvas[3], top = BAND_TOP * height / 480, tall = BAND_HEIGHT * height / 480, rotation = osd_rotation_get();
    if (!width) return;
    if (rotation) osd_rotation_set(0);
    rectangle(0, top, width, tall, BAND_PERCENT);
    letters(BAND_LEFT, BAND_TEXT * height / 480, text);
    if (of && done)
        rectangle(0, top + tall - BAR_HEIGHT, width * (int)(done < of ? done : of) / (int)of, BAR_HEIGHT, WHITE | 100);
    if (rotation) osd_rotation_set(rotation);
}

int FM_ShootingText_register(void (*draw)(void)) { return x70_screen_overlay_register_feature(draw, 0); }
