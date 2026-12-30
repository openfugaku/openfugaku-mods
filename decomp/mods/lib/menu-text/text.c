#include <limits.h>
#include "api.h"
#include "x70_text.h"
#include "ui/render/ov48b_state.h"

extern unsigned int ov48u_panel_font;

static unsigned char printable(unsigned char c)
{
    return c >= 32 && c <= 126 ? c : '?';
}

/* The stock encoder supplies 0xe100+ASCII private glyph IDs. Query those,
 * not proportional Unicode glyphs. Widths come from the live stock font. */
int x70_text_width(const char *ascii)
{
    int total = 0;
    struct ov48b_text_configuration configuration = {0};
    if (!ascii) return -1;
    if (!*ascii) return 0;
    if (!ov48b_font_engine.handle) return -1;
    configuration.width = 36;
    configuration.height = 36;
    configuration.format = 2;
    if (!ov48b_configure_font(&configuration)) return -1;
    while (*ascii) {
        unsigned int n;
        unsigned char bytes[X70_TEXT_MAX + 1];
        unsigned short encoded[X70_TEXT_MAX + 1];
        struct ov48b_text_metrics metrics = {0};
        for (n = 0; n < X70_TEXT_MAX && *ascii; ++n, ++ascii) bytes[n] = printable(*ascii);
        bytes[n] = 0;
        ov48b_encode_byte_text(bytes, encoded);
        if (!ov48b_get_text_metrics(encoded, &metrics) || metrics.width > (unsigned int)(INT_MAX - total)) return -1;
        total += metrics.width;
    }
    return total;
}

int x70_text_draw_current(int x, int y, const char *ascii)
{
    unsigned int n, bank;
    unsigned char flags;
    unsigned short origin_x, origin_y;
    char text[X70_TEXT_MAX + 1];
    int start;
    struct ov48b_resource_object *previous, *created;
    if (!ascii || y < 0 || y >= 480) return -1;
    for (n = 0; n <= X70_TEXT_MAX && ascii[n]; ++n) {
        if (n == X70_TEXT_MAX) return -1;
        text[n] = printable(ascii[n]);
    }
    text[n] = 0;
    if (!n) return 0;
    /* Follow the original dialog path without configuring another font. */
    if (x < 0 || x >= 640 || ov48u_panel_font >= 20) return -1;
    overlay_set_palette_x(x);
    overlay_set_palette_y(y);
    start = ov48b_palette.coordinate_x;
    bank = ov48u_panel_font;
    flags = ov48b_palette.flags;
    previous = ov48b_object_lists[bank].tail;
    /* Resource creation adds halfwords 6/7 to x/y. A card's slide-in
     * origin survives in the caller's drawing context; these API
     * coordinates are absolute overlay positions, including templates. */
    origin_x = ov48b_halfwords.values[6];
    origin_y = ov48b_halfwords.values[7];
    ov48b_halfwords.values[6] = 0;
    ov48b_halfwords.values[7] = 0;
    ov48b_palette.flags = flags | 0x40;
    overlay_draw_ascii_text(text);
    ov48b_palette.flags = flags;
    ov48b_halfwords.values[6] = origin_x;
    ov48b_halfwords.values[7] = origin_y;
    created = ov48b_object_lists[bank].tail;
    if (created && created != previous) created->enabled = 0;
    return (int)ov48b_palette.coordinate_x - start;
}

int x70_text_draw(int x, int y, const char *ascii, int fg, int bg,
                  int bg_alpha, enum x70_text_align align)
{
    int result;
    unsigned int bank = ov48u_panel_font;
    struct ov48b_palette_config palette = ov48b_palette;
    struct ov48b_halfword_state halfwords = ov48b_halfwords;
    if (fg < 0 || fg > X70_TEXT_DIM || bg < 0 || bg > X70_TEXT_DIM || bg_alpha < 0 || bg_alpha > 255) return -1;
    if (align < X70_TEXT_LEFT || align > X70_TEXT_CENTER) return -1;
    if (ascii && *ascii && !ov48b_font_engine.handle) return -1;
    if (align != X70_TEXT_LEFT) {
        int width = x70_text_width(ascii);
        if (width < 0) return -1;
        x -= align == X70_TEXT_RIGHT ? width : width / 2;
    }
    overlay_reset_drawing_palette();
    overlay_select_panel_font(1);
    overlay_set_palette_components(fg, 255, bg, bg_alpha);
    result = x70_text_draw_current(x, y, ascii);
    overlay_select_panel_font(bank);
    ov48b_palette = palette;
    ov48b_halfwords = halfwords;
    return result;
}

/* Stock's shooting-display guidance (the MF FOCUS CHECK and INSTANT AF hints,
 * read from its OSD objects on the X-E2S): 238x30 cells at x 120 and 362,
 * y 360 and 392, each a plate (bitmap 0 stretched over the cell), a 30x30
 * key icon at its origin and 24-unit text 42 units to its right. In MF
 * the distance scale covers the lower row, so hints take the upper one. */
#define GUIDE_X 120
#define GUIDE_RIGHT_X 362
#define GUIDE_Y 360
#define GUIDE_TEXT_X 42
#define GUIDE_TEXT_Y 3
#define GUIDE_WIDTH 238
#define GUIDE_TEXT_HEIGHT 24
#define GUIDE_HEIGHT 30
#define GUIDE_PLATE 0xff000000u
#define GUIDE_PLATE_ALPHA 160
#define ICO_GUIDANCE_OK 0xff00003au
#define ICO_GUIDANCE_BACK 0xff00003bu

int x70_text_guidance(enum x70_text_guidance_key key, const char *label)
{
    int result, x = key == X70_TEXT_GUIDANCE_OK ? GUIDE_RIGHT_X : GUIDE_X;
    unsigned int bank = ov48u_panel_font;
    struct ov48b_palette_config palette = ov48b_palette;
    struct ov48b_halfword_state halfwords = ov48b_halfwords;
    overlay_reset_drawing_palette();
    overlay_select_panel_font(1);
    overlay_set_palette_components(X70_TEXT_BLACK, GUIDE_PLATE_ALPHA, X70_TEXT_BLACK, 0);
    overlay_draw_scaled_resource(x, GUIDE_Y, GUIDE_WIDTH, GUIDE_HEIGHT, GUIDE_PLATE,
                                 0, 0, 0, 0);
    overlay_set_palette_components(X70_TEXT_WHITE, 255, X70_TEXT_BLACK, 0);
    overlay_draw_pixel_resource_default(x, GUIDE_Y, key == X70_TEXT_GUIDANCE_OK ? ICO_GUIDANCE_OK : ICO_GUIDANCE_BACK);
    result = x70_text_native_small_fit_current(x + GUIDE_TEXT_X, GUIDE_Y + GUIDE_TEXT_Y, label,
                                               GUIDE_TEXT_HEIGHT, GUIDE_WIDTH - GUIDE_TEXT_X);
    overlay_select_panel_font(bank);
    ov48b_palette = palette;
    ov48b_halfwords = halfwords;
    return result;
}

/* Stock's screen title band, as on its DRIVE screen (STILL IMAGE): white
 * across the screen at LCD y 60, 38 high, black native text centered. */
#define TITLE_Y 60
#define TITLE_HEIGHT 38
#define TITLE_TEXT_Y (-4)
#define TITLE_CENTER_X 320
#define SCREEN_WIDTH 720

int x70_text_guidance_title(const char *label)
{
    unsigned int bank = ov48u_panel_font;
    struct ov48b_palette_config palette = ov48b_palette;
    struct ov48b_halfword_state halfwords = ov48b_halfwords;
    overlay_reset_drawing_palette();
    overlay_select_panel_font(1);
    overlay_set_palette_components(X70_TEXT_WHITE, 255, X70_TEXT_BLACK, 0);
    overlay_draw_scaled_resource(0, TITLE_Y, SCREEN_WIDTH, TITLE_HEIGHT, GUIDE_PLATE, 0, 0, 0, 0);
    overlay_select_panel_font(bank);
    ov48b_palette = palette;
    ov48b_halfwords = halfwords;
    return x70_text_draw(TITLE_CENTER_X, TITLE_Y + TITLE_TEXT_Y, label, X70_TEXT_BLACK, X70_TEXT_WHITE, 0, X70_TEXT_CENTER);
}
