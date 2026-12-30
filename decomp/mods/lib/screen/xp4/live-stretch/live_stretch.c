/* The REC live view's video layer on the X-Processor 4 (X-T3 5.11, X-T4 2.12, X-S10 3.11, X-E4 2.01).
 *
 * display_layer_commit (0x010ed130, one call per display with a pending update) builds the
 * display's layer request, copies it into the display's register shadow and then writes the
 * shadow to the LCDC one word at a time. video_layer.c redirects the video layer's source size
 * write on both displays (rear screen and viewfinder) with FM_ScreenXp4_videoSource, which performs
 * that write and then, before stock writes the next three words, puts the letterboxed geometry
 * (live_fit.h) into the shadow's output origin, output size and sampling steps. Stock then
 * writes those words itself. Field evidence is in README.md. */
#include "../../include/target/fm_screen_live_stretch_provider.h"
#include "live_fit.h"

#include <stdint.h>

extern volatile unsigned char ui_mode;

enum { UI_REC = 3 };

/* Register shadow words (shadow +n is written to LCDC register +n + 0x14): the video layer's
 * output origin, output size and sampling steps, written to +0x174..+0x17c after the source size
 * at +0x170. */
enum { SHADOW_ORIGIN = 0x160 / 4, SHADOW_SIZE = 0x164 / 4,
       SHADOW_STEPS = 0x168 / 4 };
/* The register fields within those words; the bits outside them are kept as stock left them. */
#define ORIGIN_MASK 0x1fff1fffu
#define SIZE_MASK 0x0fff0fffu
#define STEPS_MASK 0x7fff7fffu
/* The display's layer request: halfword pairs (x, y) 0x58 bytes below the shadow, so at display
 * state +0x678 for the shadow at +0x6d0 (X-S10 and X-E4: +0x690 and +0x6e8). */
enum { REQUEST_BELOW_SHADOW = 0x58, REQUEST_ORIGIN = 0x0, REQUEST_SIZE = 0x4, REQUEST_SOURCE = 0x10,
       REQUEST_STEPS = 0x1c };

static uint32_t pair(uint32_t low, uint32_t high) { return low | high << 16; }
static uint32_t merge(uint32_t word, uint32_t fields, uint32_t mask) { return (word & ~mask) | (fields & mask); }

/* The shadows this file last fitted and the words it wrote into them: the rear screen's, and
 * the viewfinder's two (stock commits display 0 from one of two display states). */
enum { SHADOWS = 3 };
static struct fitted { uint32_t *shadow; uint32_t origin, size, steps; } fitted[SHADOWS];

static struct fitted *slot(uint32_t *shadow)
{
    unsigned int i;
    for (i = 0; i < SHADOWS; i++)
        if (fitted[i].shadow == shadow) return &fitted[i];
    for (i = 0; i < SHADOWS; i++)
        if (!fitted[i].shadow) return &fitted[i];
    return 0;
}

void FM_ScreenXp4_videoSource(volatile uint32_t *reg, uint32_t value, uint32_t *shadow)
{
    const volatile uint16_t *request =
        (const volatile uint16_t *)((uintptr_t)shadow - REQUEST_BELOW_SHADOW);
    struct live_layer layer;
    struct fitted *last = slot(shadow);

    *reg = value;   /* the replaced write: the video layer's source size */
    if (!last) return;
    layer.x = request[REQUEST_ORIGIN / 2] & 0x1fff;
    layer.y = request[REQUEST_ORIGIN / 2 + 1] & 0x1fff;
    layer.width = request[REQUEST_SIZE / 2] & 0xfff;
    layer.height = request[REQUEST_SIZE / 2 + 1] & 0xfff;
    layer.source_width = request[REQUEST_SOURCE / 2] & 0xfff;
    layer.source_height = request[REQUEST_SOURCE / 2 + 1] & 0xfff;
    layer.step_x = request[REQUEST_STEPS / 2] & 0x7fff;
    layer.step_y = request[REQUEST_STEPS / 2 + 1] & 0x7fff;

    if (ui_mode == UI_REC && live_fit(&layer, FM_Screen_liveStretch())) {
        last->shadow = shadow;
        last->origin = shadow[SHADOW_ORIGIN] = merge(shadow[SHADOW_ORIGIN], pair(layer.x, layer.y), ORIGIN_MASK);
        last->size = shadow[SHADOW_SIZE] = merge(shadow[SHADOW_SIZE], pair(layer.width, layer.height), SIZE_MASK);
        last->steps = shadow[SHADOW_STEPS] = merge(shadow[SHADOW_STEPS], pair(layer.step_x, layer.step_y), STEPS_MASK);
        return;
    }
    /* Not fitted this time. When the shadow still holds the words fitted last time, put the
     * request back as stock copies it; otherwise stock's own copy is there and stays. */
    if (last->shadow && shadow[SHADOW_ORIGIN] == last->origin && shadow[SHADOW_SIZE] == last->size &&
        shadow[SHADOW_STEPS] == last->steps) {
        shadow[SHADOW_ORIGIN] = merge(shadow[SHADOW_ORIGIN], pair(layer.x, layer.y), ORIGIN_MASK);
        shadow[SHADOW_SIZE] = merge(shadow[SHADOW_SIZE], pair(layer.width, layer.height), SIZE_MASK);
        shadow[SHADOW_STEPS] = merge(shadow[SHADOW_STEPS], pair(layer.step_x, layer.step_y), STEPS_MASK);
    }
    last->shadow = 0;
}
