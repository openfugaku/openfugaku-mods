#include "x70_gles.h"
#include "x70_spare_memory.h"
#include "xpp_gl_session.h"
#include "xpp_gles.h"
#include "xpp_settings.h"

#include <stdint.h>

enum {
    WIDTH = 1024,
    HEIGHT = 512,
    BAND_ROWS = 8,
    BAND_BYTES = WIDTH * BAND_ROWS * 4,
    VIEW_ROWS = 4 * BAND_ROWS,
    BUFFER_BYTES = VIEW_ROWS * WIDTH * 4,
    SCISSOR = 0x0c11,
    COLOR_BUFFER = 0x4000,
};

extern int vglib_egl_lock(void);
extern int vglib_egl_unlock(void);
extern volatile unsigned char ui_mode;

static struct xpp_gl_session FM_session;
volatile unsigned int FM_copy_probe[14];

#if FM_TILES_RESOLVE_SIMD
volatile unsigned int FM_resolve_probe;
volatile unsigned int FM_resolve_lcd_probe;

static unsigned int reference_channel(unsigned int color, unsigned int alpha)
{
    const unsigned int straight = (color * 255u + alpha / 2u) / alpha;
    return straight > 255u ? 255u : straight;
}

static unsigned int check_resolve(const struct xpp_gl_backing *backing)
{
    enum { COUNT = 256 * 256, ROWS = COUNT / WIDTH };
    uint32_t *pixels = (uint32_t *)backing->cpu;
    for (unsigned int index = 0; index < COUNT; ++index) {
        const unsigned int alpha = index >> 8;
        const unsigned int color = index & 255u;
        pixels[index] = alpha | (color << 8) | ((255u - color) << 16) |
            (((color + alpha) & 255u) << 24);
    }
    FM_xpp_resolve_alpha(backing, ROWS, 0, 0, WIDTH, ROWS);
    for (unsigned int index = 0; index < COUNT; ++index) {
        const unsigned int alpha = index >> 8;
        const unsigned int color = index & 255u;
        const uint32_t expected = alpha ? alpha | (reference_channel(color, alpha) << 8) |
            (reference_channel(255u - color, alpha) << 16) |
            (reference_channel((color + alpha) & 255u, alpha) << 24) : 0;
        if (pixels[index] != expected) return index + 1u;
    }
    return COUNT + 1u;
}

enum { LCD_PROBE_ROWS = 96, LCD_PROBE_WORDS = WIDTH * LCD_PROBE_ROWS };

static int lcd_probe_contains(unsigned int index, unsigned int left, unsigned int top,
                              unsigned int right, unsigned int bottom)
{
    const unsigned int tile = index / 64u;
    const unsigned int quadrant = index / 16u % 4u;
    const unsigned int pixel = index % 16u;
    const unsigned int x = tile % (WIDTH / 8u) * 8u +
        (quadrant & 1u) * 4u + ((pixel >> 1) & 2u) + (pixel & 1u);
    const unsigned int y = LCD_PROBE_ROWS - 1u - (tile / (WIDTH / 8u) * 8u +
        (quadrant >> 1) * 4u + ((pixel >> 2) & 2u) + ((pixel >> 1) & 1u));
    return x >= left && x < right && y >= top && y < bottom;
}

static uint32_t lcd_probe_pixel(unsigned int pair, int inside, int reference)
{
    const unsigned int alpha = inside ? (pair >> 8) & 255u : 37u;
    unsigned int blue = pair & 255u, green = 255u - blue, red = (blue + alpha) & 255u;
    if (inside && reference) {
        if (!alpha) return 0;
        blue = reference_channel(blue, alpha);
        green = reference_channel(green, alpha);
        red = reference_channel(red, alpha);
    }
    return alpha | (blue << 8) | (green << 16) | (red << 24);
}

static unsigned int check_lcd_resolve(const struct xpp_gl_backing *backing,
    unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    uint32_t *pixels = (uint32_t *)backing->cpu;
    for (int reference = 0; reference <= 1; ++reference) {
        unsigned int pair = 0;
        for (unsigned int index = 0; index < LCD_PROBE_WORDS; ++index) {
            const int inside = lcd_probe_contains(index, left, top, right, bottom);
            const uint32_t word = lcd_probe_pixel(pair, inside, reference);
            if (!reference) pixels[index] = word;
            else if (pixels[index] != word) return index + 1u;
            pair += inside;
        }
        if (!reference) FM_xpp_resolve_alpha(backing, LCD_PROBE_ROWS, left, top, right, bottom);
    }
    return LCD_PROBE_WORDS + 1u;
}
#endif

static int FM_copy_two_bands(void *context)
{
    volatile unsigned char *buffer = context;
    struct xpp_gl_backing backing;
    const unsigned int destination = (uintptr_t)buffer;

    gles_clear_color_float(0.5f, 0.25f, 0.75f, 1.0f);
    gles_clear(COLOR_BUFFER);
    gles_enable(SCISSOR);
    gles_scissor(0, 20, WIDTH, 4);
    gles_clear_color_float(0.25f, 0.75f, 0.5f, 1.0f);
    gles_clear(COLOR_BUFFER);
    gles_scissor(0, 12, WIDTH, 4);
    gles_clear_color_float(0.75f, 0.5f, 0.25f, 1.0f);
    gles_clear(COLOR_BUFFER);
    gles_disable(SCISSOR);
    gles_finish();

    int status = xpp_gl_session_color_backing(&FM_session, &backing);
    if (status) return status;
    FM_copy_probe[2] = backing.dmp;
    FM_copy_probe[3] = destination;
    FM_copy_probe[12] = FM_xpp_export_band(&FM_session, &backing, destination,
        BUFFER_BYTES, VIEW_ROWS, 1, BAND_ROWS);
    FM_copy_probe[4] = FM_xpp_export_band(&FM_session, &backing, destination,
        BUFFER_BYTES, VIEW_ROWS, BAND_ROWS, 2 * BAND_ROWS);
    FM_copy_probe[5] = *(volatile uint32_t *)(buffer + BAND_BYTES);
    FM_copy_probe[6] = FM_xpp_export_band(&FM_session, &backing, destination,
        BUFFER_BYTES, VIEW_ROWS, 2 * BAND_ROWS, 3 * BAND_ROWS);
    FM_copy_probe[7] = *(volatile uint32_t *)(buffer + 2 * BAND_BYTES);
    FM_copy_probe[8] = *(volatile uint32_t *)(buffer + 3 * BAND_BYTES - 4);
    FM_copy_probe[9] = *(volatile uint32_t *)buffer;
    FM_copy_probe[10] = *(volatile uint32_t *)(buffer + 3 * BAND_BYTES);
    FM_copy_probe[13] = *(volatile uint32_t *)(buffer + 2 * BAND_BYTES - 4);
#if FM_TILES_RESOLVE_SIMD
    FM_resolve_probe = check_resolve(&backing);
    FM_resolve_lcd_probe = check_lcd_resolve(&backing, 0, 0, 720, 96);
    if (FM_resolve_lcd_probe == LCD_PROBE_WORDS + 1u) {
        const unsigned int clipped = check_lcd_resolve(&backing, 3, 1, 719, 95);
        FM_resolve_lcd_probe += clipped;
    }
#endif
    return 0;
}

static void FM_copy_probe_start(void)
{
    if (ui_mode != 3) return;
    FM_copy_probe[0] = 1;
    void *buffer = x70_spare_memory_reserve(BUFFER_BYTES, 64);
    if (!buffer) {
        FM_copy_probe[0] = 3;
        return;
    }
    volatile unsigned char *bytes = buffer;
    for (unsigned int i = 0; i < BUFFER_BYTES; i++) bytes[i] = 0xa5;

    vglib_egl_lock();
    int status = xpp_gl_session_create(&FM_session, WIDTH, HEIGHT);
    if (!status) status = xpp_gl_session_run(&FM_session, FM_copy_two_bands, buffer);
    FM_copy_probe[1] = status;
    FM_copy_probe[11] = xpp_gl_session_destroy(&FM_session);
    vglib_egl_unlock();
    x70_spare_memory_release(buffer);
    FM_copy_probe[0] = 2;
}
XPP_LATE_START(FM_copy_probe_start);
