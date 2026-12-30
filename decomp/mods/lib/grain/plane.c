/* Grain for lib/still-passes' workers (film-grain): the prebuild on CPU0, then rows on either core, and kernel-timer
 * timing. lib/still-passes owns the plane's cache maintenance and the split between the cores. */
#include "x70mod.h"
#include "x70_grain.h"
#include "grain_shared.h"
#include "gen/grain_target.generated.h"

/* Kernel timer: a counter
 * reloading every target still_timer_reload counts and a 10 ms tick count,
 * read as lib/log's x70_timer_clock_read does. */
extern volatile unsigned int kernel_timer_current, diagnostic_trace_tick_register;
#define GRAIN_TIMER_RELOAD GRAIN_STILL_TIMER_RELOAD

/* The interrupts note infers a countdown and the emulator models one; on the
 * camera (card 8f9b352a) in-tick intervals computed as reload - counter came
 * out negative, consistent with an up-count. So the direction is detected. */
unsigned int x70_grain_timer_direction;

static void detect_timer_direction(void)
{
    unsigned int spin, first, second;
    for (;;) {
        unsigned int tick = diagnostic_trace_tick_register;
        first = kernel_timer_current;
        for (spin = 0; spin < 2000; ++spin)
            __asm__ volatile("" ::: "memory");
        second = kernel_timer_current;
        if (diagnostic_trace_tick_register == tick && second != first)
            break;
    }
    x70_grain_timer_direction = second > first ? 1u : 2u;
}

unsigned int x70_grain_timer_counts(unsigned int *ticks)
{
    unsigned int before = diagnostic_trace_tick_register, timer = kernel_timer_current;
    unsigned int after = diagnostic_trace_tick_register;
    if (before != after)
        timer = kernel_timer_current;
    *ticks = after;
    if (!x70_grain_timer_direction)
        detect_timer_direction();
    return after * GRAIN_TIMER_RELOAD + (x70_grain_timer_direction == 1u ? timer : GRAIN_TIMER_RELOAD - timer);
}

static unsigned int variant_pairs(unsigned int variant)
{
    return variant & X70_GRAIN_VARIANT_TINY_TABLE ? 32u : 64u;
}

int x70_grain_prebuild(const struct x70_grain_run *run)
{
    return x70_grain_prepare(run->width, run->strength, run->size, run->zoom, run->seed,
                             variant_pairs(run->variant), run->soft, run->pair);
}

void x70_grain_rows(const struct x70_grain_run *run, unsigned char *rows, unsigned int count, unsigned int stride,
                    unsigned int first, unsigned int lane)
{
    x70_grain_apply_view((unsigned int)rows, stride, run->width, first, count, run->size, run->seed,
                         variant_pairs(run->variant),
                         run->variant & X70_GRAIN_VARIANT_NO_PRELOAD ? X70_GRAIN_PATH_NO_PRELOAD : X70_GRAIN_PATH_CACHED,
                         lane);
}

void FM_GrainTile_run(const struct x70_grain_run *run, unsigned char *pixels, unsigned int count, unsigned int stride,
                      unsigned int first, unsigned int left, unsigned int span, unsigned int lane)
{
    FM_GrainStore_tile((unsigned int)pixels, stride, run->width, first, count, left, span,
                       run->variant & X70_GRAIN_VARIANT_NO_PRELOAD ? X70_GRAIN_PATH_NO_PRELOAD : X70_GRAIN_PATH_CACHED,
                       lane);
}
