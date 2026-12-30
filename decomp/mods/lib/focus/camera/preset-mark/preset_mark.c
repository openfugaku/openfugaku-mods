/* The preset's mark: a badge above the MF badge and a triangle under the MF
 * distance bar (owner's mockups A+D). Port of patch.S draw_common, .Limgobj,
 * .Llabel, .Limgraw and .Lvisible.
 *
 * Badge: armed = 2 px cyan outline on a dark translucent fill, fired = filled
 * cyan with dark content, refused = filled red with white content; it holds
 * the snap mark (a triangle into a stop bar) and the distance label, and its
 * width follows the label. Triangle: hollow while armed, filled after a snap,
 * centered on the distance on the MF scale. Shown only in REC with native
 * C_REC idle, focus mode MF and stock's shooting symbols visible.
 *
 * Every shape is an OSD image object from lib/osd-image, using the body
 * view's painter and layout, queued by a lib/menu screen overlay that runs at
 * the end of every stock overlay render. Visibility is decided there; stock
 * redraws whenever focus mode, display mode, REC state or aperture change,
 * and the feature posts a redraw when the badge state changes. Solid
 * rectangles are one-pixel rows drawn with stride 0. Label glyphs point into
 * the atlas in the current ink. Bitmaps: assets.json. */
#include <string.h>
#include "x70mod.h"
#include "../../include/fm_focus_preset.h"
#include "../../include/fm_focus_preset_mark.h"
#include "../../include/fm_focus_preset_view.h"
#include "snap_assets.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"

#ifndef READ
#define READ(value) (*(volatile __typeof__(value) *)&(value))
#endif

#define ROW_WIDTH 160                   /* widest rectangle (row assets) */

/* ---------------------------------------------------------- options
 * Defaults = DEFAULTS of tools/x70_snap_focus_patch.py; 720x480 LCD pixels. */
X70_SHARED int snap_icon_x = 6;             /* icon offset in the box */
X70_SHARED int snap_icon_y = 4;
X70_SHARED int snap_label_x = 30;           /* label offset in the box */
X70_SHARED int snap_label_y = 5;
X70_SHARED int snap_label_pad = 7;          /* space right of the label */
X70_SHARED int snap_border = 2;             /* armed outline */

/* ---------------------------------------------------------- objects */

/* An asset at its natural size, or rows stretched to width x height (patch
 * .Limgobj; 0 = natural). */
static void asset(const struct x70_osd_painter *painter, int x, int y, unsigned int index, unsigned int width, unsigned int height)
{
    x70_osd_paint_asset(painter, x, y, &snap_assets[index], width, height);
}

#ifdef XPP_TARGET
#define FONT_SCRATCH(name) X70_DATA_REGION_BULK(name)
#else
#define FONT_SCRATCH(name)
#endif

#define FONT_CYAN  0x70c4f5u
#define FONT_INK   0x0e1820u
#define FONT_WHITE 0xfafafau

/* One glyph mask, tinted for each label rather than three tinted sheets. The stock object pool retains this
 * pointer through the overlay pass. snap_draw queues one label per pass, after the pool has been reset. */
unsigned char FM_snap_font_pixels[sizeof snap_font_mask * 4]
    FONT_SCRATCH(snap_font_pixels) __attribute__((aligned(16)));

static void label(const struct x70_osd_painter *painter, int x, int y,
                  unsigned int ink, const char *text)
{
    const struct x70mod_image sheet = {
        FM_snap_font_pixels, SNAP_FONT_MASK_WIDTH, SNAP_FONT_MASK_HEIGHT, SNAP_FONT_MASK_WIDTH, 0
    };
    FM_Osd_tintCoverage(FM_snap_font_pixels, snap_font_mask, sizeof snap_font_mask, ink);
    x70_osd_paint_text(painter, x, y, &sheet, snap_glyphs, SNAP_GLYPH_COUNT, text);
}

/* ---------------------------------------------------------- draw */

static int (*wanted)(struct FM_FocusPresetMark *mark);

static void draw_mark(const struct FM_FocusPresetMark *mark)
{
    struct FM_FocusPresetView view;
    struct x70_osd_painter painter;
    const char *text = mark->label;
    char buffer[8];
    unsigned int row, icon, font, triangle;
    int x, y, w, h, border, label_x, label_y, label_pad, icon_x, icon_y;
    int marker = !mark->label;

    h = READ(snap_badge_h);
    label_x = READ(snap_label_x); label_y = READ(snap_label_y);
    label_pad = READ(snap_label_pad);
    icon_x = READ(snap_icon_x); icon_y = READ(snap_icon_y);
    if (h <= 0 || h > 480 || label_x < 0 || label_x > ROW_WIDTH ||
        label_pad < 0 || label_pad > ROW_WIDTH || label_y < 0 || label_y >= h ||
        icon_x < 0 || icon_x > ROW_WIDTH || icon_y < 0 || icon_y >= h) return;

    if (mark->state == FM_FocusPresetMark_FIRED) {
        row = SNAP_ROW_CYAN; icon = SNAP_ICON_INK; font = FONT_INK;
    } else if (mark->state == FM_FocusPresetMark_BLOCKED) {
        row = SNAP_ROW_RED; icon = SNAP_ICON_WHITE; font = FONT_WHITE;
    } else {
        row = SNAP_ROW_DARK; icon = SNAP_ICON_CYAN; font = FONT_CYAN;
    }
    if (marker && !(text = FM_FocusPreset_targetText(mark->target, mark->hyperfocal, buffer))) return;
    /* The target and its caption belong together: a choice made meanwhile
     * waits for the next drawing. */
    if (marker && mark->hyperfocal != !!(READ(snap_hyperfocal) || READ(snap_hyperfocal_once))) return;
    if (!FM_FocusPreset_graphicsView(&view, marker ? mark->target : 0, marker, mark->hyperfocal)) return;
    if (marker && mark->hyperfocal != !!(READ(snap_hyperfocal) || READ(snap_hyperfocal_once))) return;
    painter = (struct x70_osd_painter){view.image, view.context};
    x = view.badge_x;
    y = view.badge_y;
    w = label_x + x70_osd_text_width(snap_glyphs, SNAP_GLYPH_COUNT, text) + label_pad;
    if (w > ROW_WIDTH) return;
    if (w > 0) {
        asset(&painter, x, y, row, w, h);                                     /* box */
        if (mark->state == FM_FocusPresetMark_ARMED) {
            border = READ(snap_border);
            if (border > w / 2) border = w / 2;
            if (border > h / 2) border = h / 2;
            if (border > 0) {
                asset(&painter, x, y, SNAP_ROW_CYAN, w, border);
                asset(&painter, x, y + h - border, SNAP_ROW_CYAN, w, border);
                if (h > 2 * border) {
                    asset(&painter, x, y + border, SNAP_ROW_CYAN, border, h - 2 * border);
                    asset(&painter, x + w - border, y + border, SNAP_ROW_CYAN, border, h - 2 * border);
                }
            }
        }
        asset(&painter, x + icon_x, y + icon_y, icon, 0, 0);
        label(&painter, x + label_x, y + label_y, font, text);
    }
    if (view.triangle_x != 0) {                                               /* triangle under the bar */
        triangle = mark->state == FM_FocusPresetMark_FIRED ? SNAP_TRI_FILLED : SNAP_TRI_HOLLOW;
        asset(&painter, view.triangle_x - (snap_assets[triangle].width >> 1), view.triangle_y, triangle, 0, 0);
    }
}

/* The end of every overlay render, on the overlay render task. */
void snap_draw(void)
{
    struct FM_FocusPresetMark mark = {0};
    if (FM_FocusPreset_uiMode() != 3) return;
    if (wanted(&mark) && FM_FocusPreset_overlayVisible())
        draw_mark(&mark);
}

void FM_FocusPresetMark_start(int (*wanted_now)(struct FM_FocusPresetMark *mark))
{
    wanted = wanted_now;
    x70_screen_overlay_register(snap_draw);
}
