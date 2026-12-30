#include "api.h"
#include "drivers/display/display_input_state.h"
#include "compositor_engines.h"

/* X70 1.10 graphics subset of display_apply_saved_state (962d54) for the
 * session's output engine (compositor_engines.h: 0 HDMI, 1 LCD). Do not
 * flush the video plane, clear processing or dispatch its completion queues
 * from the timing IRQ: those still belong to the original THROUGH path.
 * These are publication registers; their silicon latch edge is unresolved. */
/* Control word bits 20..27, the graphics fields save_graphics owns. */
#define GRAPHICS_CONTROL_FIELDS (0xffU << 20)

void x70_compositor_publish_graphics(unsigned int engine)
{
    unsigned int *saved = (void *)&display_saved_bank.contexts[engine];
    unsigned char *bytes = (void *)saved;
    struct DisplayInputContext *input = &display_input_bank.contexts[engine];
    volatile unsigned int *registers = COMPOSITOR_ENGINE_REGISTERS(engine);
    unsigned int flags = input->flags, g, c;
    if (display_context_selection.option) flags ^= 5;
    saved[1] = (saved[1] & ~0x3cU) | (flags & 0x3c);
    for (g = 0; g < 2; ++g) {
        unsigned int base = 0x50 + g * 0x4c;
        int adjustment[4] = {(flags >> (2 + g * 2)) & 1,
            (flags >> (3 + g * 2)) & 1,
            g ? bytes[9] & 3 : (bytes[8] >> 4) & 3, 4};
        for (c = 0; c < 4; ++c)
            saved[(base + 12 + c * 16) / 4] = input->group_values[g][c];
        if (input->vertical_offset || input->horizontal_offset)
            display_adjust_coordinates(engine, (void *)(bytes + base + 12), adjustment);
    }
    /* Shared words: update only the graphics fields owned by save_graphics.
     * Read-modify-write preserves the live video configuration at publication. */
    registers[0] = (registers[0] & ~GRAPHICS_CONTROL_FIELDS) | (saved[0] & GRAPHICS_CONTROL_FIELDS);
    registers[1] = (registers[1] & ~0x3cU) | (flags & 0x3c);
    registers[2] = (registers[2] & ~0xff0U) | (saved[2] & 0xff0);
    for (g = 0; g < 2; ++g) {
        unsigned int base = (0x50 + g * 0x4c) / 4;
        unsigned int offset = g * 0x50;
        registers[(0x34 + offset) / 4] = saved[base];
        registers[(0x40 + offset) / 4] = saved[base + 1];
        registers[(0xe0 + g * 4) / 4] = saved[base + 2];
        for (c = 0; c < 4; ++c) {
            registers[(0x44 + offset) / 4 + c] = saved[base + 3 + c * 4];
            registers[(0x54 + offset) / 4 + c] = saved[base + 4 + c * 4];
            registers[(0x64 + offset) / 4 + c] = saved[base + 5 + c * 4];
            registers[(0x74 + offset) / 4 + c] = saved[base + 6 + c * 4];
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
