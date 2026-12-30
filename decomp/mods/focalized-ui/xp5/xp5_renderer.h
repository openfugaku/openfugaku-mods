#ifndef FOCALIZED_XP5_RENDERER_H
#define FOCALIZED_XP5_RENDERER_H

/* RENDERER on X-Processor 5 bodies (renderer.c): who paints the app's
 * pages, the processor (strips, the default) or the camera's graphics
 * unit. */
#include <stdint.h>

struct FM_Text;

/* The camera part's first display update (camera.c): start the setting's
 * section of FUJIMOD/SETTINGS.JSN. */
void Focalized_xp5RendererStart(void);
/* The DIAGNOSTICS row: who paints the open page now, how often the
 * graphics unit did not take a page or gave one up, and the step it last
 * failed at. */
void Focalized_xp5RendererText(struct FM_Text *out);
/* 1 once the saved choice was read or cannot be, 0 before. */
int Focalized_xp5RendererKnown(void);

/* For checks and emulator runs. */
struct Focalized_Xp5RendererState {
    /* RENDERER's value: 0 PROCESSOR, 1 GRAPHICS UNIT. */
    int graphics_unit;
    /* x70_settings_start's answer (0x7fffffff before it ran), the section's
     * decodes and encodes, and changes made on the row. */
    int32_t start_status;
    uint32_t decodes, encodes, changes;
    /* The hold that ends a kept session of the unit when the image is
     * taken back (x70_lifetime_hold's answer), and how often it ran. */
    int32_t hold;
    uint32_t retreats;
    /* The image is going, or nothing would say when it does: no session is
     * kept any more. */
    uint32_t retreated;
};
extern struct Focalized_Xp5RendererState Focalized_xp5RendererState;

#endif
