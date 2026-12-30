/* The report screen's pixels, written straight into a finished OSD frame. */
#include "paint.h"
#include "fm_qr_grid.h"
#include "generated/font.h"
#include "generated/brand.h"

enum { WHITE = 0xffffffffu, BLACK = 0x000000ffu, TRACK = 0x303030ffu, FONT_ROWS = 9, FONT_COLUMNS = 5, FONT_PITCH = 6 };

int report_paint_knows(const struct FM_OsdSurface *surface)
{
    return FM_OsdSurface_valid(surface) && surface->width == REPORT_SCREEN_WIDTH &&
        surface->height == REPORT_SCREEN_HEIGHT;
}

int report_paint_window(const struct FM_OsdSurface *frame, struct FM_OsdSurface *window)
{
    if (!FM_OsdSurface_valid(frame) || frame->width < REPORT_SCREEN_WIDTH || frame->height < REPORT_SCREEN_HEIGHT)
        return 0;
    *window = (struct FM_OsdSurface){frame->pixels, REPORT_SCREEN_WIDTH, REPORT_SCREEN_HEIGHT, frame->pitch};
    return 1;
}

/* One caption at the panel's left margin, cut at the panel's text width as
 * the cached panel cut it. */
static void caption(const struct FM_OsdSurface *surface, const char *text, int y, unsigned int scale)
{
    struct FM_OsdSurface clipped = *surface;
    unsigned int cell, row;
    if (!text) return;
    if (clipped.width > REPORT_TEXT_X + REPORT_TEXT_WIDTH) clipped.width = REPORT_TEXT_X + REPORT_TEXT_WIDTH;
    for (cell = 0; text[cell] && cell * FONT_PITCH * scale < REPORT_TEXT_WIDTH; cell++) {
        unsigned char ch = (unsigned char)text[cell];
        if (ch < 32 || ch > 126) continue;
        for (row = 0; row < FONT_ROWS; row++)
            FM_OsdSurface_cells(&clipped, REPORT_TEXT_X + (int)(cell * FONT_PITCH * scale),
                                y + REPORT_PANEL_TOP + (int)(row * scale), report_font[ch - 32][row],
                                FONT_COLUMNS, scale, WHITE);
    }
}

static void brand(const struct FM_OsdSurface *surface)
{
    enum { ROWS = sizeof report_brand / sizeof report_brand[0], COLUMNS = sizeof report_brand[0] - 1, SCALE = 3 };
    unsigned int row, column;
    for (row = 0; row < ROWS; row++)
        for (column = 0; column < COLUMNS; column++) {
            unsigned int end = column;
            if (report_brand[row][column] != '#') continue;
            while (end + 1 < COLUMNS && report_brand[row][end + 1] == '#') end++;
            FM_OsdSurface_fill(surface, REPORT_TEXT_X + (int)(column * SCALE), REPORT_PANEL_TOP + (int)(row * SCALE),
                               (end - column + 1) * SCALE, SCALE, WHITE);
            column = end;
        }
}

void report_paint_panel(const struct FM_OsdSurface *surface, const struct report_picture *picture)
{
    if (!report_paint_knows(surface)) return;
    brand(surface);
    caption(surface, picture->build, 48, 2);
    if (picture->qr || picture->loading) {
        caption(surface, "scan to", 96, 3);
        caption(surface, "report", 126, 3);
        caption(surface, "usb debug enabled", 188, 2);
    } else {
        caption(surface, "report failed", 75, 2);
        caption(surface, picture->failure, 100, 2);
    }
    if (picture->usb_hint) caption(surface, "EXIT ends debug", 390, 2);
}

void report_paint_progress(const struct FM_OsdSurface *surface, unsigned int fill)
{
    enum { WIDTH = REPORT_PROGRESS_WIDTH + 2, HEIGHT = REPORT_PROGRESS_HEIGHT };
    if (!report_paint_knows(surface)) return;
    if (fill > WIDTH - 2) fill = WIDTH - 2;
    FM_OsdSurface_fill(surface, REPORT_PROGRESS_X, REPORT_PROGRESS_Y, WIDTH, HEIGHT, WHITE);
    /* Inside the outline, the columns after the fill are the track. */
    FM_OsdSurface_fill(surface, REPORT_PROGRESS_X + 1 + (int)fill, REPORT_PROGRESS_Y + 1,
                       WIDTH - 2 - fill, HEIGHT - 2, TRACK);
}

void report_paint_qr(const struct FM_OsdSurface *surface, const uint8_t *qr)
{
    struct FM_QrGrid grid;
    int size, x, y;
    if (!report_paint_knows(surface) || !qr) return;
    size = FM_QrGrid_size(qr);
    grid = FM_QrGrid_fit(size, REPORT_QR_SIDE, REPORT_QR_SIDE, FM_QR_QUIET_MODULES);
    /* Whole-pixel modules inside the quiet zone, or no code at all. */
    if (grid.scale < 1) return;
    for (y = 0; y < size; y++)
        for (x = 0; x < size;) {
            int end = FM_QrGrid_runEnd(qr, x, y);
            if (FM_QrGrid_dark(qr, x, y))
                FM_OsdSurface_fill(surface, REPORT_QR_X + grid.x + x * grid.scale, grid.y + y * grid.scale,
                                   (unsigned int)((end - x) * grid.scale), (unsigned int)grid.scale, BLACK);
            x = end;
        }
}
