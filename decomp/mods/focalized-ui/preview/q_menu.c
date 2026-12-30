/* Q's 4x4 tile grid with stock value artwork, drawn through
 * Focalized_QValue exactly as the live Q screen draws it. Every value takes
 * the Q screen's white ink, and the focused tile keeps the grid's gray
 * highlight, so the preview prepares the same GVFF templates and paints the
 * camera does.
 *
 *   mise run focal-preview -- decomp/mods/focalized-ui/preview/q_menu.c \
 *       --function preview --out /tmp/q-menu.png */
#include "../q_value.c"
#include "focal_q_paints.h"
#include "focal_components.h"

#include <string.h>

void FM_FocalHost_changed(void) {}

/* The sample hands every tile its artwork; the live catalogue is not linked. */
void Focalized_qValueArtwork(unsigned int setting, unsigned int key,
                             struct Focalized_QArtwork out[2])
{
    (void)setting;
    (void)key;
    memset(out, 0, 2 * sizeof *out);
}

/* The stock Q screen's values in the emulator, one row per tile: menu tree
 * 0xad's children 0..15, each record resolved as Focalized_qRead resolves it
 * (emulator readback 2026-11-24). A width is 9/8 of the resource's native
 * width, stock's 640-unit overlay stretched to 720 pixels
 * (x70_vectors_measure); a height is the resource's native height. ISO's
 * automatic choices draw stock's composed value (0xff0005aa is AUTO 3200),
 * not the record word's ICON_ISO_AUTO_3. */
struct preview_value {
    unsigned int id, width, height;
};

static const struct preview_value preview_value_table[16][2] = {
    {{0xff000565u, 90, 48}},                         /* SELECT CUSTOM   */
    {{0xff0005aau, 90, 48}},                         /* ISO AUTO 3200   */
    {{0xff000572u, 90, 48}},                         /* DYNAMIC RANGE   */
    {{0xff0005e1u, 90, 48}},                         /* WHITE BALANCE   */
    {{0xff0005c8u, 45, 48}, {0xff000523u, 45, 48}},  /* NOISE REDUCTION */
    {{0xff0005cbu, 90, 48}},                         /* IMAGE SIZE      */
    {{0xff0005d2u, 90, 48}},                         /* IMAGE QUALITY   */
    {{0xff000582u, 90, 48}},                         /* FILM SIMULATION */
    {{0xff000593u, 45, 48}, {0xff000523u, 45, 48}},  /* HIGHLIGHT TONE  */
    {{0xff0005deu, 45, 48}, {0xff000523u, 45, 48}},  /* SHADOW TONE     */
    {{0xff000568u, 45, 48}, {0xff000523u, 45, 48}},  /* COLOR           */
    {{0xff0005d8u, 45, 48}, {0xff000523u, 45, 48}},  /* SHARPNESS       */
    {{0xff0005d7u, 45, 48}, {0xff00052cu, 45, 48}},  /* SELF-TIMER      */
    {{0xff000564u, 90, 48}},                         /* AF MODE         */
    {{0xff00058au, 90, 48}},                         /* FLASH MODE      */
    {{0xff0005d9u, 45, 48}, {0xff000523u, 45, 48}},  /* LCD BRIGHTNESS  */
};

static struct Focal_Grid preview_grid = {FOCAL_QUICK_MENU_GRID_LAYOUT};
static struct Focalized_QArtwork preview_tiles[16][2];

static void preview_tile_content(unsigned int index, const void *context)
{
    (void)context;
    static const Clay_Color ink = {255, 255, 255, 255};
    FOCALIZED_Q_VALUE(.art = preview_tiles[index], .color = ink, .index = index);
}

static void preview_tile(void *context, unsigned int index, int focused)
{
    (void)context;
    FOCAL_GRID_TILE(.grid = &preview_grid, .index = index, .focused = focused);
}

static void preview_values(void)
{
    for (unsigned int i = 0; i < 16; ++i) {
        memset(preview_tiles[i], 0, sizeof preview_tiles[i]);
        const unsigned int paint_set = Focalized_qValuePaintSet();
        for (unsigned int part = 0; part < 2; ++part) {
            const struct preview_value *value = &preview_value_table[i][part];
            struct Focalized_QArtwork *art = &preview_tiles[i][part];
            if (!value->id) continue;
            art->id = value->id;
            art->width = value->width;
            art->height = value->height;
            art->kind = FOCALIZED_Q_VALUE_VECTOR;
            art->paint_set = paint_set;
        }
    }
    preview_grid.live = 1;
    preview_grid.content = preview_tile_content;
    preview_grid.context = 0;
}

void preview(const void *opaque)
{
    static int initialized;
    (void)opaque;
    if (!initialized) {
        initialized = 1;
        preview_values();
    }
    FOCAL_COMPONENT(QPreview) {
        CLAY(FOCAL_ID("viewfinder"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(720), CLAY_SIZING_FIXED(480)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = {34, 43, 45, 255},
        }) {
            CLAY(FOCAL_ID("q-grid"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            }) {
                FOCAL_GRID(.grid = &preview_grid, .count = 16, .focused = 0,
                           .tile = preview_tile);
            }
        }
    }
}
