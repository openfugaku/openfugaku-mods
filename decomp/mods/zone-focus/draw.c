/* Zone focus overlay: a line of text (focus distance, near and far limits,
 * the hyperfocal marker) over a short bar scale, as a lens DOF scale. Every
 * shape is an OSD image object queued during the stock overlay render.
 *
 * lib/focus reads the distance and gives the painter and the place on the
 * display stock draws now (fm_focus_distance.h): the block is centered above
 * the focus-distance scale and the badge row, clear of the stock indicators.
 * Shown only in REC idle with the stock shooting symbols visible, in manual
 * focus, or in any focus mode when SHOW IN AF is on. */
#include "fm_focus_distance.h"
#include "zone.h"
#include "zone_font.h"

/* For tuning; the center and top on the rear screen, moved alike on the others. */
#define CENTER_X 360
#define TOP 330
int zone_center_x = CENTER_X;
int zone_top = TOP;
int zone_box_h = 26;
int zone_pad = 8;
int zone_text_y = 3;
int zone_bar_w = 240;
int zone_bar_h = 6;
int zone_bar_gap = 4;

/* The readout's two inks. */
enum {
    ZONE_INK_WHITE = (250u << 16) | (250u << 8) | 250u,
    ZONE_INK_AMBER = (245u << 16) | (185u << 8) | 66u,
};

/* Solid rows, stretched to a rectangle by a zero stride: A,B,G,R bytes. */
#define PIXEL(rgb, alpha) \
    (((rgb) & 0xffu) << 8 | ((rgb) >> 8 & 0xffu) << 16 | ((rgb) >> 16 & 0xffu) << 24 | (alpha))
#define ROW_WIDTH 320
#define ROW(name, width, rgb, alpha) \
    static const unsigned int name[width] __attribute__((aligned(16))) = {[0 ... (width) - 1] = PIXEL(rgb, alpha)}
ROW(row_dark, ROW_WIDTH, 0x0a1016u, 175u);
ROW(row_cyan, ROW_WIDTH, 0x70c4f5u, 255u);
ROW(row_white, 4, 0xfafafau, 255u);
ROW(row_amber, 4, 0xf5b942u, 255u);

static void rect(const struct FM_FocusDistanceView *view, int x, int y, const unsigned int *row, int width, int height)
{
    view->image(view->context, x, y, row, (unsigned int)width, (unsigned int)height, 0);
}

static void bar(const struct FM_FocusDistanceView *view, int x, int y, const struct FM_DepthOfField *zone)
{
    unsigned int width = (unsigned int)READ(zone_bar_w), height = (unsigned int)READ(zone_bar_h);
    int near_x = (int)zone_scale_x(zone->near_mm, width), far_x = (int)zone_scale_x(zone->far_mm, width);
    int focus_x = (int)zone_scale_x(zone->focus_mm, width), hyper_x = (int)zone_scale_x(zone->hyperfocal_mm, width);

    rect(view, x, y, row_dark, (int)width, (int)height);
    if (far_x > near_x)
        rect(view, x + near_x, y, row_cyan, far_x - near_x, (int)height);
    if (zone->hyperfocal_mm && zone->hyperfocal_mm < ZONE_SCALE_FAR_MM)
        rect(view, x + hyper_x - 1, y - 3, row_amber, 2, (int)height + 6);
    focus_x = focus_x < 1 ? 1 : focus_x > (int)width - 1 ? (int)width - 1 : focus_x;
    rect(view, x + focus_x - 1, y - 4, row_white, 3, (int)height + 8);
}

void zone_draw(void)
{
    struct zone_view *view = &zone_view;
    struct FM_FocusDistance reading;
    struct FM_FocusDistanceView display;
    unsigned int ink;
    int x, y, w, center;

    view->draws++;
    if (!FM_FocusDistance_read(&reading) || !FM_FocusDistance_symbolsShown())
        return;
    view->pulses = reading.position;
    view->n100 = reading.f_number_100;
    view->focal_tenths = reading.focal_tenths;
    view->coc_um = zone_coc_um();
    FM_DepthOfField_limits(reading.distance_mm, reading.focal_tenths, reading.f_number_100, view->coc_um, &view->zone);
    if (!view->zone.hyperfocal_mm || !FM_FocusDistance_view(&display))
        return;
    center = display.center_x + READ(zone_center_x) - CENTER_X;
    y = display.top + READ(zone_top) - TOP;
    zone_format_readout(zone_text, &view->zone, READ(zone_feet) != 0);
    ink = view->zone.focus_mm == FM_DEPTH_OF_FIELD_INFINITE || zone_at_hyperfocal(&view->zone) ? ZONE_INK_AMBER : ZONE_INK_WHITE;
    w = (int)zone_text_width(zone_text) + 2 * READ(zone_pad);
    x = center - w / 2;
    rect(&display, x, y, row_dark, w, READ(zone_box_h));
    (void)zone_text_image(&display, x + READ(zone_pad), y + READ(zone_text_y), zone_text, ink);
    bar(&display, center - READ(zone_bar_w) / 2, y + READ(zone_box_h) + READ(zone_bar_gap) + 4, &view->zone);
    view->drawn++;
}
