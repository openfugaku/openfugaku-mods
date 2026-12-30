#ifdef FM_GPU_CALIBRATION
#include "x70mod.h"
#include "fm_gpu_calibration.h"

/* EXR II launch indices and completion bits from
 * graphics/backend/graphics_register_sequences.c. */
X70_SHARED struct FM_GPU_Sample *volatile FM_GPU_active;

void FM_GPU_commands(unsigned int words)
{
    struct FM_GPU_Sample *s = FM_GPU_active;
    if (s) s->words += words;
}

void FM_GPU_launch(int index)
{
    struct FM_GPU_Sample *s = FM_GPU_active;
    if (!s) return;
    if (index == 0x20f0) {
        s->lists++;
        s->list_start = FM_GPU_clock();
    } else if (index == 0xc18) {
        if (!s->copies++) s->first_copy_start = FM_GPU_clock();
        s->copy_start = s->copies == 1 ? s->first_copy_start : FM_GPU_clock();
    } else if (index == 0x1c) {
        s->fills++;
        s->fill_start = FM_GPU_clock();
    } else s->fault = 2;
}

void FM_GPU_interrupt(unsigned int bits)
{
    struct FM_GPU_Sample *s = FM_GPU_active;
    if (!s) return;
    unsigned int now = FM_GPU_clock();
    if (bits & (1u << 31)) {
        s->list_irqs++;
        s->list_irq = now;
    }
    if (bits & (1u << 30)) {
        if (!s->copy_irqs++) s->first_copy_irq = now;
        s->copy_irq = now;
    }
    if (bits & (1u << 26)) {
        s->fill_irqs++;
        s->fill_irq = now;
    }
}
#endif
