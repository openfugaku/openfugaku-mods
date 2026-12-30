/* lib/menu/screen-overlays on the X-T4 2.12: PIC0, the LCD controllers' picture layer FujiMod
 * owns (own_layer.c). */
#ifndef SCREEN_OVERLAY_OWN_LAYER_H
#define SCREEN_OVERLAY_OWN_LAYER_H
#include <stdint.h>

/* What one controller's PIC0 shows. address 0: off. */
struct own_layer {
    uint32_t address;         /* Y,Y,Cb,Cr pixel pairs (format 0), aligned to 32 bytes */
    int16_t x, y;             /* panel position */
    uint16_t width, height;   /* source pixels; width even */
    uint16_t pitch;           /* pixels a row, a multiple of 32 */
    uint16_t step_x, step_y;  /* source pixels per panel pixel, 4.12; 0x1000 is 1:1 */
    uint8_t alpha;            /* the whole layer, 255 opaque */
};

/* Publishes what controller slot (0 viewfinder, 1 rear screen) should show from its next
 * programming on. Any task; the last call wins. */
void own_layer_set(unsigned int slot, const struct own_layer *layer);

/* Applies the published layer to controller `controller`'s requests; frame_tick.c calls it right
 * before stock programs controller 0, and own_layer.c's own hook before controller 1. */
void own_layer_programming(unsigned int controller);

#endif
