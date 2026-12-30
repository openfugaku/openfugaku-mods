/* recipes on x100f-212: the X70's live-view texts. (1) Q's top bar (recipes/menu.c active_text, the
 * X100VI's Q header): over the Q screen, "C2 Recipe Name" with " *" while the current settings differ from it, in the
 * strip above the tiles that the X100F's Q screen leaves empty (X70 title at OSD x 20, y 0); nothing for BASE.
 * (2) The TRYING banner over live view (recipes/try.c: "TRYING - NAME", white,
 * centered at X70 (320, 96) on a black backing of alpha 160/255) while a TRY waits for KEEP or UNDO (rx_trying).
 *
 * Drawing: one type-7 rectangle and one type-0xd text object through osd_line_object_draw, the camera-proven OSD
 * path tone-curve's screen and lib/menu's labels draw with, queued from lib/menu/screen-overlays' pass (the entry of
 * screen_draw_finish = overlay_draw_active_aux_text, run by both stock screen-draw dispatchers after the screen's
 * view draws; stock draws the shooting screen several times a second, so no redraw request of our own). Shown on the
 * shooting screen only (ui mode REC, no menu): MENU while trying opens the menu and the banner goes with it; KEEP or
 * UNDO clear rx_trying and the next pass draws nothing. A passive overlay: skipped while a foreground painter
 * (tone-curve's screen) is up.
 *
 * Cost: the ui task's render pass only; no timer, no task, no hook of its own. Off (not trying) it is one compare per
 * pass. While trying it is a name copy and two stock objects per pass, during a shot too (capture.md R2/R3: no timer
 * work, nothing near the 1 ms / 2 ms budgets; no stock call that waits or posts).
 */
#include "x70mod.h"
#include "x70_screen_overlay.h"
#include "recipes_xpp.h"

#if defined(XPP_RECIPES_FULL) && !defined(XPP_RECIPES_FILES)
extern volatile int rx_trying;
extern volatile unsigned char ui_mode, menu_open;
extern char osd_canvas[];               /* +2 width, +6 height (u16) */
extern char menu_node[];                /* +4 the open table's ID: 3 on the Q screen (below) */
extern char osd_rectangle_template[];   /* the stock custom-frame line object, type 7 */
extern void osd_line_object_draw(void *object);
extern int osd_rotation_get(void);
extern void osd_rotation_set(int degrees);

enum {
    MODE_REC = 3,
    OBJECT_SIZE = 0x54, OBJECT_TEXT = 0x8, OBJECT_TYPE = 0xc, OBJECT_X = 0x10, OBJECT_Y = 0x12, OBJECT_OFFSET = 0x14,
    OBJECT_W = 0x18, OBJECT_H = 0x1a, OBJECT_STYLE = 0x28, OBJECT_ALPHA = 0x3c, TEXT_OBJECT = 0xd,
    FONT = 30, TEXT_ADVANCE = 17,       /* tone-curve's text metrics on this body */
    X70_X = 320, X70_Y = 96, BACKING = 63,   /* X70 alpha 160/255, as percent */
    NAME_MAX = 24,                      /* the X70's banner name length */
    /* The Q screen's node: table 0xf4eb4c (RAM), ID 3 (QUICK_SELECTABLE_TBL's ID), cursor = the tile; emulator
     * x100f-212 2026-11-11 (lib/menu's QUICK_SCREEN_ID 2 is the X-T20's). A Q tile's popup is another table. */
    QUICK_SCREEN = 3, Q_X = 20, Q_Y = 4, Q_TEXT_MAX = 36,   /* Q bar: X70 position; 36 characters fit 600 px */
};
static unsigned char objects[2][OBJECT_SIZE] __attribute__((aligned(4)));
static char text[9 + NAME_MAX + 1];
static char q_text[Q_TEXT_MAX + 1];
/* Tests: passes that drew the banner, and the Q bar. */
volatile unsigned int rx_banner_draws, rx_qbar_draws;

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

/* One white stock text line from (x, y) on a black backing of its width (n characters). */
static void draw_line(const char *line, int n, int x, int y, int w)
{
    unsigned char *o;
    unsigned int *style;
    int rotation = osd_rotation_get(), span = n * TEXT_ADVANCE;
    if (rotation) osd_rotation_set(0);  /* canvas coordinates, as tone-curve and lib/framing */
    o = template_object(0);             /* the backing, behind the text only */
    put16(o, OBJECT_X, x - 4 < 0 ? 0 : x - 4);
    put16(o, OBJECT_Y, y + 2);
    put16(o, OBJECT_OFFSET, 0);
    put16(o, OBJECT_OFFSET + 2, 0);
    put16(o, OBJECT_W, span + 8 > w ? w : span + 8);
    put16(o, OBJECT_H, FONT + 4);
    o[OBJECT_ALPHA] = BACKING;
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
    style[5] = 0xffffff00u | 100;       /* +0x3c alpha 100, white */
    osd_line_object_draw(o);
    if (rotation) osd_rotation_set(rotation);
}

static void banner_draw(void)
{
    int index = rx_trying, w, h, n;
    const char *name;
    w = (int)((unsigned char *)osd_canvas)[2] | (int)((unsigned char *)osd_canvas)[3] << 8;
    h = (int)((unsigned char *)osd_canvas)[6] | (int)((unsigned char *)osd_canvas)[7] << 8;
    if (w <= 0 || h <= 0 || ui_mode != MODE_REC) return;
    if (menu_open) {                    /* the Q screen: its top bar (off the Q screen: one compare) */
        const char *bar;
        if (*(volatile unsigned int *)(menu_node + 4) != QUICK_SCREEN || !(bar = rx_q_header())) return;
        for (n = 0; n < Q_TEXT_MAX && bar[n]; ++n) q_text[n] = bar[n];
        q_text[n] = 0;
        draw_line(q_text, n, Q_X * w / 640, Q_Y * h / 480, w);
        ++rx_qbar_draws;
        return;
    }
    if (index < 0 || index >= rx_count) return;
    name = rx_recipes[index].name;
    text[0] = 'T', text[1] = 'R', text[2] = 'Y', text[3] = 'I', text[4] = 'N', text[5] = 'G';
    text[6] = ' ', text[7] = '-', text[8] = ' ';
    for (n = 0; n < NAME_MAX && name[n]; ++n) text[9 + n] = name[n] >= ' ' && name[n] <= '~' ? name[n] : '?';
    text[9 + n] = 0;
    n += 9;
    draw_line(text, n, X70_X * w / 640 - n * TEXT_ADVANCE / 2, X70_Y * h / 480, w);
    ++rx_banner_draws;
}

static void start(void) { (void)x70_screen_overlay_register(banner_draw); }
X70_INIT_LATE(start);
#endif
