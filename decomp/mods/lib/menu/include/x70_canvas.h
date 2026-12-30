/* Candidate custom graphics contract; CANVAS.md. Not yet a consumer port. */
#ifndef X70_CANVAS_H
#define X70_CANVAS_H
#include "x70_menu.h"

enum x70_canvas_host { X70_CANVAS_OVERLAY, X70_CANVAS_CARD };
enum x70_canvas_role {
    X70_CANVAS_INK, X70_CANVAS_PAPER, X70_CANVAS_ACCENT,
    X70_CANVAS_DIM, X70_CANVAS_SELECTED_INK, X70_CANVAS_SELECTED_PAPER,
    X70_CANVAS_ROLES
};
struct x70_canvas_rect { int x, y, width, height; };
struct x70_canvas_colors { int palette[X70_CANVAS_ROLES]; };
/* Fixed stock film-picker paints; geometry remains the host's parameter. */
enum x70_canvas_plate_role {
    X70_CANVAS_PLATE_TITLE, X70_CANVAS_PLATE_BODY,
    X70_CANVAS_PLATE_NAME, X70_CANVAS_PLATE_BAND,
    X70_CANVAS_PLATE_COLUMN, /* stock choice backing: black, alpha 127 */
    X70_CANVAS_PLATES
};
/* UILIB overlay draw only, outside a slot callback. 640x480 OSD coordinates,
 * half-open extent, clipped; no redraw. Zero when hidden/closing/clipped,
 * one when submitted, -1 for invalid arguments or a nested slot draw. */
int x70_canvas_plate(enum x70_canvas_plate_role role,
                     const struct x70_canvas_rect *rect);

struct x70_canvas;
struct x70_canvas_context {
    const struct x70_canvas *canvas;
    enum x70_canvas_host host;
    struct x70_canvas_rect body;
    struct x70_canvas_rect region;
    int origin_x, origin_y;
    unsigned int bank;
    struct x70_canvas_colors colors;
};
struct x70_canvas {
    struct x70_canvas_rect inset;
    unsigned int flags;
    void *user;
    void (*draw)(const struct x70_canvas_context *, void *user);
    int (*input)(unsigned int key, unsigned int phase, void *user);
    /* Overlay-host adapter: called on EACH render, before entering drawing.
     * Return 1 and supply the current body, or 0 to omit this pass. */
    int (*body_fn)(void *user, struct x70_canvas_rect *body);
    const struct x70_canvas_colors *colors; /* NULL: host/theme defaults */
};
/* Step 1: the existing overlay still owns its lifetime, background/text and
 * input. Mount never opens/closes it or reroutes a key. Declarations and
 * their body/color providers have stable storage. Render once per selected
 * slot per pass, between the consumer's background and text. */
int x70_canvas_mount(const struct x70_menu_item *overlay,
                     const struct x70_canvas *slots, unsigned int count);
int x70_canvas_unmount(void);
int x70_canvas_select(unsigned int mask);
int x70_canvas_render(unsigned int slot);
void x70_canvas_changed(unsigned int slot_mask);
#define X70_CANVAS_RECTANGLE_OVERFLOW 1u
#define X70_CANVAS_BAD_BODY 2u
unsigned int x70_canvas_status(void);
void x70_canvas_clear_status(unsigned int mask);
/* First fixture adapter: body comes from the library's host, inset is
 * relative to it. CANVAS.md proposes the final mount/slot spelling. */
int x70_canvas_open_overlay(const struct x70_canvas *canvas, const struct x70_canvas_rect *body);
int x70_canvas_open_card(const struct x70_canvas *canvas, const struct x70_menu_item *host,
                         const struct x70_canvas_rect *body);
int x70_canvas_close(void);
int x70_canvas_leave(void);
int x70_canvas_active(void);
void x70_canvas_redraw(void);
void x70_canvas_card_draw(const struct x70_menu_item *host);
int x70_canvas_card_input(const struct x70_menu_item *host, unsigned int key, unsigned int phase);
/* Local coordinates, half-open rectangles; entirely clipped fills return 0.
 * Positive means submitted, -1 means invalid call. Calls require the live
 * draw context, in UILIB. Stock color/pane state is restored on return. */
int x70_canvas_fill(const struct x70_canvas_context *context,
                    int x, int y, int width, int height,
                    enum x70_canvas_role role, unsigned int alpha);
extern void (*x70_canvas_theme_scope)(enum x70_canvas_host host, int enter);
extern void (*x70_canvas_theme_colors)(enum x70_canvas_host host, struct x70_canvas_colors *colors);

/* Native proportional UTF-8 text, in absolute 640x480 overlay coordinates.
 * TITLE/VALUE are white; NAME/BODY are the picker's black name/description.
 * x anchors left/right/centre alignment. Stock role widths clip the result.
 * UILIB live-overlay or foreground-screen draw only; 0 hidden/empty/clipped,
 * 1 submitted, 2 truncated
 * at a whole-glyph boundary (possibly empty), negative on error. No ellipsis.
 * A resource has stable storage; text_fn is read again on every draw pass. */
struct x70_text_resource;
enum x70_canvas_text_role {
    X70_CANVAS_TEXT_TITLE, X70_CANVAS_TEXT_NAME,
    X70_CANVAS_TEXT_BODY, X70_CANVAS_TEXT_VALUE,
    X70_CANVAS_TEXT_HELP, /* white 30x36 stock footer font */
    X70_CANVAS_TEXT_ROLES
};
enum x70_canvas_text_align {
    X70_CANVAS_TEXT_LEFT, X70_CANVAS_TEXT_RIGHT, X70_CANVAS_TEXT_CENTRE
};
int x70_canvas_text(enum x70_canvas_text_role role, int x, int y,
                    const struct x70_text_resource *resource,
                    enum x70_canvas_text_align align);
/* Unclipped native bitmap span in OSD units, including stock bearings and
 * spaces; 0 empty, -1 invalid/unavailable, -2 glyph capacity exceeded.
 * UILIB only; independent of overlay visibility, no object allocation. */
int x70_canvas_text_width(enum x70_canvas_text_role role, const char *text);
/* Sticky native text/help diagnostics, separate from the graphics-slot
 * status above. Clearing a bit never causes a draw or provider call. */
#define X70_CANVAS_NATIVE_TRUNCATED 1u
#define X70_CANVAS_NATIVE_HELP_OVERFLOW 2u
/* Spare memory refused the glyph storage: the text was not drawn. */
#define X70_CANVAS_NATIVE_NO_MEMORY 4u
unsigned int x70_canvas_native_status(void);
void x70_canvas_clear_native_status(unsigned int mask);

enum x70_canvas_hint_key {
    X70_CANVAS_HINT_BACK, X70_CANVAS_HINT_OK, X70_CANVAS_HINT_MENU,
    X70_CANVAS_HINT_DISP, X70_CANVAS_HINT_DOWN, X70_CANVAS_HINT_LEFT,
    X70_CANVAS_HINT_RIGHT, X70_CANVAS_HINT_UP, X70_CANVAS_HINT_DIAL,
    X70_CANVAS_HINT_KEYS
};
struct x70_canvas_hint { enum x70_canvas_hint_key key; const char *label; };
/* Stock native help glyph plus proportional label. Stable label storage;
 * NULL draws the glyph only. Same visibility/return rules as canvas_text. */
int x70_canvas_key_hint(int x,int y,enum x70_canvas_hint_key key,const char *label);
/* Stock shooting-menu footer at (0,432), native border and help style.
 * The array has stable storage; 1..8 entries, with stock two-space gaps.
 * Measure the complete run first. -2 and NATIVE_HELP_OVERFLOW mean it cannot
 * fit with the stock right cap; no border, text or object is submitted. */
int x70_canvas_help_bar(const struct x70_canvas_hint *hints,unsigned int count);
#endif
