/* A feature's counter and notice on the shooting display (../../include/
 * fm_stock_display_notes.h) on X-Processor Pro, in the EXR II places.
 *
 * No glyph sheet: one type-7 rectangle (the plate) and one type-0xd stock text object per line through
 * osd_line_object_draw, the camera-proven path of recipes' TRYING banner and tone-curve's screen, queued from
 * lib/menu/screen-overlays' pass (stock draws the shooting screen several times a second, so no redraw request of
 * our own). Positions scale from the EXR II 720 x 480 to the OSD canvas, so the EVF and the LCD both show them. The
 * overlay reads state and queues at most five objects: no wait, no post, no allocation, also during a shot. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#ifdef FM_XT20_STOCK_MENU
#include "fm_xt20_status.h"
#endif
#include "../../include/fm_stock_display_notes.h"

extern char osd_canvas[];               /* +2 width, +6 height (u16) */
extern char osd_rectangle_template[];   /* the stock custom-frame line object, type 7 */
extern void osd_line_object_draw(void *object);
extern int osd_rotation_get(void);
extern void osd_rotation_set(int degrees);

enum {
    OBJECT_SIZE = 0x54, OBJECT_TEXT = 0x8, OBJECT_TYPE = 0xc, OBJECT_X = 0x10, OBJECT_Y = 0x12, OBJECT_OFFSET = 0x14,
    OBJECT_W = 0x18, OBJECT_H = 0x1a, OBJECT_STYLE = 0x28, OBJECT_ALPHA = 0x3c, TEXT_OBJECT = 0xd,
    FONT = 30, TEXT_ADVANCE = 17,       /* tone-curve's and recipes' text metrics on this body */
    PLATE = 75,                         /* percent */
    X70_W = 720, X70_H = 480, COUNTER_RIGHT = 664, COUNTER_TOP = 52, NOTICE_TOP = 96,
};

static void (*reader)(struct FM_StockDisplayNotes *);
static struct FM_StockDisplayNotes notes;   /* the texts the queued objects name */
static unsigned char objects[2][OBJECT_SIZE] __attribute__((aligned(4)));

static void put16(unsigned char *object, unsigned int offset, int value)
{
    object[offset] = (unsigned char)value;
    object[offset + 1] = (unsigned char)(value >> 8);
}

static unsigned char *template_object(unsigned int i)
{
    unsigned int k;
    for (k = 0; k < OBJECT_SIZE; ++k) objects[i][k] = (unsigned char)osd_rectangle_template[k];
    return objects[i];
}

static int length(const char *text)
{
    int n = 0;
    while (text[n]) ++n;
    return n;
}

/* White stock text from (x, y) on its dark plate (canvas pixels). */
static int plate_text(const char *line, int x, int y, int w, int margin)
{
    unsigned char *o;
    unsigned int *style;
    int span = length(line) * TEXT_ADVANCE;
    int left;
    if (x < 4 + margin) x = 4 + margin;
    left = x - 4 - margin;
    o = template_object(0);
    put16(o, OBJECT_X, left);
    put16(o, OBJECT_Y, y + 2);
    put16(o, OBJECT_OFFSET, 0);
    put16(o, OBJECT_OFFSET + 2, 0);
    put16(o, OBJECT_W, x + span + 4 > w ? w - left : span + 8 + margin);
    put16(o, OBJECT_H, FONT + 4);
    o[OBJECT_ALPHA] = PLATE;
    o[OBJECT_ALPHA + 1] = o[OBJECT_ALPHA + 2] = o[OBJECT_ALPHA + 3] = 0;
    osd_line_object_draw(o);
    o = template_object(1);
    o[OBJECT_TYPE] = TEXT_OBJECT;
    *(unsigned int *)(o + OBJECT_TEXT) = (unsigned int)line;
    put16(o, OBJECT_X, x);
    put16(o, OBJECT_Y, y);
    put16(o, OBJECT_OFFSET, 0);
    put16(o, OBJECT_OFFSET + 2, 0);
    style = (unsigned int *)(o + OBJECT_STYLE);
    style[0] = FONT << 16, style[1] = FONT, style[2] = FONT, style[3] = 0, style[4] = 0xf;
    style[5] = 0xffffff00u | 100;       /* white, alpha 100 */
    osd_line_object_draw(o);
    return x;
}

#ifdef FM_XT20_STOCK_MENU
/* The film roll beside a counter of exposures. */
enum { ROLL_ICON_SIZE = 28, ROLL_ICON_MARGIN = 33, ICON_RESOURCE = 4 };
extern const unsigned int rec_film_sprite_object[];

static void draw_roll_icon(int x, int y)
{
    unsigned int i;
    unsigned char *object = objects[0];
    for (i = 0; i < OBJECT_SIZE / 4; ++i)
        ((unsigned int *)object)[i] = rec_film_sprite_object[i];
    ((unsigned int *)object)[ICON_RESOURCE / 4] = FM_Xt20_filmRollArtwork();
    put16(object, OBJECT_X, x);
    put16(object, OBJECT_Y, y);
    put16(object, OBJECT_OFFSET, 0);
    put16(object, OBJECT_OFFSET + 2, 0);
    put16(object, OBJECT_W, ROLL_ICON_SIZE);
    put16(object, OBJECT_H, ROLL_ICON_SIZE);
    osd_line_object_draw(object);
}
#endif

static void draw_counter(int w, int h)
{
    int x = COUNTER_RIGHT * w / X70_W - length(notes.counter) * TEXT_ADVANCE;
    int y = COUNTER_TOP * h / X70_H;
#ifdef FM_XT20_STOCK_MENU
    if (notes.counts_film) {
        x = plate_text(notes.counter, x, y, w, ROLL_ICON_MARGIN);
        draw_roll_icon(x - ROLL_ICON_MARGIN, y + 4);
        return;
    }
#endif
    (void)plate_text(notes.counter, x, y, w, 0);
}

static void draw(void)
{
    int w, h, rotation;
    notes = (struct FM_StockDisplayNotes){{0}, false, {0}};
    reader(&notes);
    if ((!notes.counter[0] && !notes.notice[0]) || !x70_menu_rec_without_active_menu()) return;
    w = (int)((unsigned char *)osd_canvas)[2] | (int)((unsigned char *)osd_canvas)[3] << 8;
    h = (int)((unsigned char *)osd_canvas)[6] | (int)((unsigned char *)osd_canvas)[7] << 8;
    if (w <= 0 || h <= 0) return;
    rotation = osd_rotation_get();
    if (rotation) osd_rotation_set(0);  /* canvas coordinates, as tone-curve and recipes */
    if (notes.counter[0]) draw_counter(w, h);
    if (notes.notice[0])
        (void)plate_text(notes.notice, (w - length(notes.notice) * TEXT_ADVANCE) / 2, NOTICE_TOP * h / X70_H, w, 0);
    if (rotation) osd_rotation_set(rotation);
}

int FM_StockDisplay_showNotes(void (*read)(struct FM_StockDisplayNotes *out))
{
    if (!read || reader) return -22;
    reader = read;
    __sync_synchronize();
    return x70_screen_overlay_register(draw);
}

/* Stock draws the shooting screen several times a second. */
void FM_StockDisplay_notesChanged(void) {}
