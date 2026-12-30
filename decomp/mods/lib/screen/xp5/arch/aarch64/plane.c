#include "screen_stock.h"
#include "screen_xp5_target.generated.h"
#include "plane.h"
#include "fm_event.h"
#include "fm_linear_osd.h"
#include "osd_rle.h"
#include "../../../include/fm_screen_rows.h"

FM_EVENT_DEFINE(FM_ScreenShootingOverlay);
FM_EVENT_DEFINE(FM_ScreenShootingSigns);

/* Signs first: a later painter that paints under keeps off them. */
static void publish(const struct FM_ScreenShootingOverlay *frame)
{
    const struct FM_ScreenShootingSigns signs = {frame};
    FM_ScreenShootingSigns_emit(&signs);
    FM_ScreenShootingOverlay_emit(frame);
}

struct surface {
    uint8_t *rows;
    uint16_t *lengths;
    unsigned int width, height, stride;
};

/* Stock presents an uncached surface. Stage whole aligned words so editing
 * needs one read and one write per word. The GUI task has a small stack.
 * One workspace per linked provider, shared by all painters and screens. */
enum { ROW_BYTES = 1536, REC = 3 };
static struct {
    unsigned int busy;
    struct osd_rle_span spans[FM_SCREEN_OVERLAY_SPANS];
    uint64_t input[ROW_BYTES / 8], output[ROW_BYTES / 8];
} workspace;

/* Only the emulator leaves a converted plane linear. OSD_LINEAR_ABGR says its
 * pixels keep the camera's byte order, alpha first, which is also the span and
 * RLE word; otherwise they are B, G, R, A. The converter pads width to 16
 * pixels and adds a row. Paint only the visible extent. */
static void paint_linear(void *opaque, FM_ScreenRow row, void *self, int under)
{
    const struct surface *surface = opaque;
    for (unsigned int y = 0; y < surface->height; ++y) {
        unsigned int count = row(self, y, workspace.spans);
        if (!count || count > FM_SCREEN_OVERLAY_SPANS)
            continue;
        unsigned int i;
        for (i = 0; i < count; ++i) {
            const struct osd_rle_span *span = &workspace.spans[i];
            if (span->x1 < span->x0 || (i && span->x0 < workspace.spans[i - 1].x1))
                break;
        }
        if (i != count)
            continue;
        volatile uint32_t *pixels = (volatile uint32_t *)(surface->rows + y * surface->stride);
        for (i = 0; i < count; ++i) {
            const struct osd_rle_span *span = &workspace.spans[i];
            uint32_t pixel = SCREEN_XP5_OSD_LINEAR_ABGR ? span->color
                                                        : (span->color >> 8) | (span->color << 24);
            unsigned int end = span->x1 < surface->width ? span->x1 : surface->width;
            for (unsigned int x = span->x0; x < end; ++x)
                if (!under || !(SCREEN_XP5_OSD_LINEAR_ABGR ? pixels[x] & 0xff : pixels[x] >> 24))
                    pixels[x] = pixel;
        }
    }
}

static void paint_encoded(void *opaque, FM_ScreenRow row, void *self, int under)
{
    const struct surface *surface = opaque;
    /* The hardware RLE encoder pads width up to a 16-pixel multiple (stride / 4),
     * while painters emit spans for visible surface->width. */
    unsigned int encoded_width = surface->stride / 4u;
    unsigned int capacity = surface->stride < ROW_BYTES ? surface->stride : ROW_BYTES;
    for (unsigned int y = 0; y < surface->height; ++y) {
        unsigned int length = surface->lengths[y];
        if (length > capacity || length % OSD_RLE_RUN_BYTES)
            continue;
        unsigned int count = row(self, y, workspace.spans);
        if (!count || count > FM_SCREEN_OVERLAY_SPANS)
            continue;
        unsigned int clipped = 0, i;
        for (i = 0; i < count; ++i) {
            struct osd_rle_span span = workspace.spans[i];
            if (span.x1 < span.x0 || (i && span.x0 < workspace.spans[i - 1].x1))
                break;
            if (span.x0 >= surface->width)
                continue;
            if (span.x1 > surface->width)
                span.x1 = surface->width;
            workspace.spans[clipped++] = span;
        }
        if (i != count || !clipped)
            continue;
        volatile uint64_t *words = (volatile uint64_t *)(surface->rows + y * surface->stride);
        for (unsigned int i = 0; i < (length + 7) / 8; ++i)
            workspace.input[i] = words[i];
        unsigned int written = osd_rle_overlay_row((uint8_t *)workspace.output, capacity,
            (const uint8_t *)workspace.input, length, encoded_width, workspace.spans, clipped, under);
        if (!written)
            continue;
        for (unsigned int i = written; i % 8; ++i)
            ((uint8_t *)workspace.output)[i] = 0;
        for (unsigned int i = 0; i < (written + 7) / 8; ++i)
            words[i] = workspace.output[i];
        surface->lengths[y] = (uint16_t)written;
    }
}

/* Treat the lengths as a single format contract. Other plane formats
 * can have zero words in their metadata that look like transparent rows.
 * Validate the table before any painter writes to either buffer. */
static int encoded_rows(const struct surface *surface)
{
    for (unsigned int y = 0; y < surface->height; ++y) {
        unsigned int length = surface->lengths[y];
        if (length > surface->stride || length % OSD_RLE_RUN_BYTES)
            return 0;
    }
    return 1;
}

int FM_Screen_shootingShown(void)
{
    return osd_ui_mode == REC && !osd_menu_active;
}

void FM_Screen_overlayPlane(const uint16_t *dimensions, uint8_t *rows, uint16_t *lengths)
{
    if (dimensions && rows && lengths && !((uintptr_t)rows & 3) && !((uintptr_t)lengths & 1) &&
        dimensions[0] && dimensions[0] <= 4096 && dimensions[1] && dimensions[1] <= 4096 &&
        FM_Screen_shootingShown() &&
        !__atomic_exchange_n(&workspace.busy, 1, __ATOMIC_ACQUIRE)) {
        struct surface surface = {rows, lengths, dimensions[0], dimensions[1],
                                  ((dimensions[0] + 15u) & ~15u) * 4u};
        struct FM_ScreenShootingOverlay frame = {surface.width, surface.height, &surface, paint_encoded};
        /* A short length table may have fewer than 32 readable bytes.
         * The first two magic bytes cannot be a legal run byte count. */
        if (surface.height >= 16 && lengths[0] == ('X' | '6' << 8)) {
            struct FM_LinearOSD plane;
            if (FM_LinearOSD_decode((const volatile uint8_t *)lengths, (uintptr_t)rows, &plane) &&
                plane.stride == surface.stride && plane.height == surface.height + 1) {
                frame.paint = paint_linear;
                publish(&frame);
            }
        } else if (!((uintptr_t)rows & 7) && encoded_rows(&surface)) {
            publish(&frame);
        }
        __atomic_store_n(&workspace.busy, 0, __ATOMIC_RELEASE);
    }
}
