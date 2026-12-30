#ifndef X70_TEXT_H
#define X70_TEXT_H

/* X70 1.10, initialized UILIB overlay task only. Native 640x480 coordinates;
 * LCD x scales by 9/8. Width is advance, not the tight visible ink bounds.
 * Drawing accepts at most 32 bytes; width can measure longer strings.
 * Unsupported bytes become '?' in BOTH drawing and measurement. */
#define X70_TEXT_MAX 32
#define X70_TEXT_NAME 0x6c
#define X70_TEXT_DIM 0x6d
#define X70_TEXT_BLACK 0
#define X70_TEXT_WHITE 7
enum x70_text_align { X70_TEXT_LEFT, X70_TEXT_RIGHT, X70_TEXT_CENTER };

/* Returns native advance, or -1 for null/unavailable font/invalid arguments.
 * Empty text returns 0 and queues nothing. Right/centre use x as the anchor.
 * fg/bg are stock palette indices (0..0x6d); fg opacity is 255, bg_alpha
 * is 0..255. Public drawing uses front menu bank 1, normal unscaled text,
 * preserving the caller's palette, halfwords and bank afterward. */
int x70_text_width(const char *ascii);
int x70_text_draw(int x, int y, const char *ascii, int fg, int bg,
                  int bg_alpha, enum x70_text_align align);

/* Template adapter: keep the current bank/font/palette/style. Like the stock
 * ASCII routine it leaves palette x at the text end and y at the supplied y.
 * This is the shared cache-bypass/animation handling used by menu-dialog. */
int x70_text_draw_current(int x, int y, const char *ascii);

/* A key hint in stock's shooting-display key-hint cells, where it draws
 * FOCUS CHECK and INSTANT AF in MF: the plate, the key icon and the label.
 * BACK takes the left cell, MENU/OK the right. */
enum x70_text_guidance_key { X70_TEXT_GUIDANCE_BACK, X70_TEXT_GUIDANCE_OK };
int x70_text_guidance(enum x70_text_guidance_key key, const char *label);
/* A title in stock's screen title band (its DRIVE screen's): white across
 * the top, black text centered. */
int x70_text_guidance_title(const char *label);

#define X70_NATIVE_TEXT_MAX 128

/* Native catalog glyphs, shared with canvas. UTF-8/BMP, without the E100
 * debug-font remapping. Capacity excludes the terminating UTF-16 zero.
 * Returns glyph count, -1 for invalid input, -2 for capacity. */
int x70_text_encode_native(const char *text, unsigned short *out, unsigned int capacity);
/* Unscaled stock menu bitmap span (30x36 on X70 1.10), including bearings. */
int x70_text_native_width(const char *text);
/* Stock menu font/palette/pane/clip and resolved callback bank. Uses stock's
 * reset-per-pass 50 x 33-word text cache; long runs reserve consecutive
 * cache rows (up to 128 glyphs). No permanent resource allocation.
 * Alignment uses x as the anchor. Returns bitmap span or a negative error. */
int x70_text_native_current(int x, int y, const char *text, enum x70_text_align align);

/* Stock text-object box: x is the left edge and extent its OSD width.
 * Retain native alignment (0 left, 2 right, 1 center) and alignment extent
 * before object measurement/append, as ov48b_create_resource does. */
int x70_text_native_box_current(int x, int y, unsigned int extent,
                                const char *text, enum x70_text_align align);

/* Row-label adapter: optional native icon glyph is joined with the label
 * before stock rasterization/LCD scaling. Shrink only the Latin cell width
 * to fit available OSD units; preserve height/pitch/palette/pane/clip/bank.
 * available excludes a separately drawn bitmap icon's measured advance. */
int x70_text_native_row(int x, int y, const char *text, unsigned short icon, unsigned int available);
/* Fit complete plain text, splitting long runs at stock cache-row boundaries
 * before measurement/rasterization. Each run receives its share of the width. */
int x70_text_native_fit_current(int x, int y, const char *text, unsigned int available);
/* As x70_text_native_fit_current, with the stock menu cell, its width and
 * pitch scaled to cell_height OSD units before fitting. */
int x70_text_native_small_fit_current(int x, int y, const char *text, unsigned int cell_height,
                                      unsigned int available);

/* Right-aligned at right, shrinking the Latin cell width (as
 * x70_text_native_row) so the run fits available OSD units. Draws nothing
 * and returns -2 when even the narrowest cell does not fit. */
int x70_text_native_fit_right(int right, int y, const char *text, unsigned int available);

/* What a stock or native draw added: mark the object lists, draw, then ask
 * for the rightmost edge of the objects appended since, in the pane
 * coordinates the x70_text_native_* calls take (-1 when nothing was added). */
struct x70_text_mark { const void *tails[20]; };
void x70_text_objects_mark(struct x70_text_mark *mark);
int x70_text_objects_right(const struct x70_text_mark *mark);
int x70_text_native_icon_advance(void);

#endif
