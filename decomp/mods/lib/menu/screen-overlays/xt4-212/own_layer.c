/* lib/menu/screen-overlays on the X-T4 2.12: PIC0, a picture layer of the LCD controllers that
 * FujiMod owns (own_layer.h).
 *
 * Each controller composes three layers (enable word, register +0x08): PIC1 (bit 4, live view;
 * bit 0 adds a second block the viewfinder uses for video wider than 1920 pixels), PIC0 (bit 8,
 * registers +0x130..+0x160, one alpha for the whole layer at +0x160) and the OSD (bit 12, A,B,G,R
 * with an alpha per pixel). In REC and in menus stock leaves PIC0 off (emulated X-T4: enable word
 * 0x11010, two layers scanned). 0x0122e66c rebuilds a controller's register image from its
 * request fields whenever a change is pending (state +4), so the layer is shown by setting
 * requests, as stock's own setters do (lcdcSetPICWorkArea 0x0122c4cc, the address 0x0122c624,
 * lcdcSetPICParam 0x0122c744, the enable 0x0122c868), never by editing the image: the next
 * rebuild would undo that. The requests are applied right before 0x0122e66c runs, in its (interrupt callback) context.
 *
 * Camera probes on 2026-11-29 (X-T4 2.12, rear screen and viewfinder, 60 and 240 fps video):
 * - PIC0 shows on both screens in REC, above live view (PIC1) and below the OSD: stock's OSD
 *   pixels and the FujiMod identity drawn there covered the layer's bars.
 * - Format 0 (Y,Y,Cb,Cr pixel pairs, the order of stock's test pattern 0x020fb420) shows the
 *   expected colors; alpha 0x80 at +0x10 of the parameter record blends the whole layer; steps
 *   0x800 double its size. In the viewfinder the bars held in all 668 frames of 4.5 s at 240 fps
 *   while the identity drawn into the OSD beside them flickered.
 * - In menus the layer is hidden: the menu's OSD is opaque over it. The menus keep drawing into
 *   stock's surface (frame_tick.c).
 * - Format 3 (4 bytes a pixel) has no alpha per pixel in any packing (+0x0c, 0..3): its bytes 1..3
 *   act as signed components (0x00 and 0xff alike, 0x80 the extreme), byte 0 as nothing visible.
 *   Unused here.
 *
 * Stock also drives PIC0 (its test pattern, the display-mode table 0x0229aa34, the viewfinder's
 * split of wide video in 0x0122e66c itself). While stock has PIC0 on at an address that is not
 * ours, this yields. */
#include <stdint.h>
#include "x70mod.h"
#include "own_layer.h"

#define LCDC_STATE 0x01ac853cu
#define LCDC_STATE_STRIDE 0xb24u
#define LCDC_PENDING 0x4u     /* 1: requests changed since the last programming */
#define LCDC_HELD 0x5u        /* 1: a stock update is in progress (0x012336cc .. 0x0123371c) */
#define LCDC_OPEN 0x40u       /* 0: controller not opened, every setter refuses */
#define LCDC_MODE 0x48u       /* 2: controller 0 shows controller 1's layers (menus) */
#define LCDC_MIRRORED 2u
#define PIC0_HIGH 0xd0u       /* byte, address bits 32-33 in bits 0-1 */
#define PIC0_ADDRESS 0xd4u
#define PIC0_AREA 0xe8u       /* clip window on the panel: x, y, width, height */
#define LAYER_ENABLES 0xf9u   /* bit 0: PIC0 (+0x08 bit 8); bit 4: OSD (bit 12) */
#define PIC0_PARAM 0x1deu     /* struct pic_param */

/* lcdcSetPICParam's record, as 0x0121a074 builds it for 0x0122c744 (0x16 bytes). */
struct pic_param {
    int16_t x, y;             /* position on the panel */
    uint16_t width, height;   /* source pixels */
    uint16_t step_x, step_y;  /* source pixels per panel pixel, 4.12; 0x1000 is 1:1 */
    uint8_t packing;          /* +0x0c, register bits 24-25 */
    uint8_t unused_0d;
    uint16_t pitch;           /* +0x0e, pixels a row, a multiple of 32 */
    uint8_t alpha;            /* +0x10, the whole layer (register +0x160) */
    uint8_t zero[3];
    uint8_t format_20, format_16; /* format index 0x0121eccc: 0 (2 bytes a pixel, Y,Y,Cb,Cr),
                                     1 (16 bytes for 6), 2 (1), 3 (both: 4 bytes a pixel) */
};
_Static_assert(sizeof(struct pic_param) == 0x16, "lcdcSetPICParam record");

/* Published by one writer: the record not in use, then the index (lock-free for the reader). */
static struct own_layer own_layer_wanted[2][2];
static volatile unsigned int own_layer_current[2];
/* The address this module last put in PIC0's requests, per controller; 0: none. */
static uint32_t own_layer_owned[2];
/* Diagnostics: requests written, programmings yielded to stock's PIC0. */
volatile unsigned int own_layer_applied[2], own_layer_yields[2];

void own_layer_set(unsigned int slot, const struct own_layer *layer)
{
    unsigned int next;
    if (slot >= 2) return;
    next = own_layer_current[slot] ^ 1u;
    own_layer_wanted[slot][next] = *layer;
    __asm__ volatile("dmb" : : : "memory");
    own_layer_current[slot] = next;
}

static volatile uint8_t *lcdc_state(unsigned int slot)
{
    return (volatile uint8_t *)(LCDC_STATE + slot * LCDC_STATE_STRIDE);
}

/* As the commit 0x0122c2b0 and 0x0122add8: pending unless held, and controller 0 too while it
 * shows controller 1's layers. */
static void own_layer_pending(unsigned int slot)
{
    volatile uint8_t *state = lcdc_state(slot), *state0 = lcdc_state(0);
    __asm__ volatile("dmb" : : : "memory");
    state[LCDC_PENDING] = 1;
    if (slot == 1 && state[LCDC_MODE] == LCDC_MIRRORED && !state0[LCDC_HELD]) state0[LCDC_PENDING] = 1;
}

static void own_layer_apply(unsigned int slot)
{
    volatile uint8_t *state = lcdc_state(slot);
    volatile int16_t *area = (volatile int16_t *)(state + PIC0_AREA);
    volatile uint16_t *param = (volatile uint16_t *)(state + PIC0_PARAM);
    volatile uint32_t *address = (volatile uint32_t *)(state + PIC0_ADDRESS);
    struct own_layer want = own_layer_wanted[slot][own_layer_current[slot]];
    struct pic_param p = {0};
    const uint16_t *words = (const uint16_t *)&p;
    int enabled, same = 1;
    uint16_t out_width, out_height;

    if (!state[LCDC_OPEN] || state[LCDC_HELD]) return;
    /* Mirrored, controller 0 scans controller 1's requests (copied by 0x0122e66c). */
    if (slot == 0 && state[LCDC_MODE] == LCDC_MIRRORED) return;
    enabled = state[LAYER_ENABLES] & 1u;
    if (enabled && *address != own_layer_owned[slot]) {
        own_layer_yields[slot]++;
        return;
    }
    if (!want.address || !want.step_x || !want.step_y) {
        if (!enabled || !own_layer_owned[slot]) return;
        state[LAYER_ENABLES] &= (uint8_t)~1u;
        own_layer_owned[slot] = 0;
        own_layer_applied[slot]++;
        own_layer_pending(slot);
        return;
    }
    out_width = (uint16_t)(((uint32_t)want.width << 12) / want.step_x);
    out_height = (uint16_t)(((uint32_t)want.height << 12) / want.step_y);
    p.x = want.x;
    p.y = want.y;
    p.width = want.width;
    p.height = want.height;
    p.step_x = want.step_x;
    p.step_y = want.step_y;
    p.pitch = want.pitch;
    p.alpha = want.alpha;
    if (!enabled || *address != want.address || area[0] != want.x || area[1] != want.y ||
        (uint16_t)area[2] != out_width || (uint16_t)area[3] != out_height)
        same = 0;
    for (unsigned int i = 0; same && i < sizeof p / 2; i++)
        if (param[i] != words[i]) same = 0;
    if (same) return;
    state[PIC0_HIGH] &= (uint8_t)~3u;
    *address = want.address;
    area[0] = want.x;
    area[1] = want.y;
    area[2] = (int16_t)out_width;
    area[3] = (int16_t)out_height;
    for (unsigned int i = 0; i < sizeof p / 2; i++) param[i] = words[i];
    state[LAYER_ENABLES] |= 1u;
    own_layer_owned[slot] = want.address;
    own_layer_applied[slot]++;
    own_layer_pending(slot);
}

/* From the instruction before each wrapper's call of 0x0122e66c (system mode with interrupts enabled only). */
void own_layer_programming(unsigned int controller)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    if (controller >= 2 || (cpsr & 0x9fu) != 0x1fu) return;
    own_layer_apply(controller);
}

/* Both wrappers' loads of the controller index right before their call of 0x0122e66c are hooked by
 * frame_tick.c, which calls own_layer_programming() and then draws into a surface about to be
 * scanned. */
