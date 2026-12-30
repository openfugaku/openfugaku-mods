#ifndef FM_XPP_CONTEXT_H
#define FM_XPP_CONTEXT_H

/* Current execution identity, using target-bound ThreadX symbols. A task can
 * migrate between cores; IRQ/FIQ and idle contexts remain local to one core.
 * Equal TCB pointers alone do not identify nested interrupt execution.
 */
struct FM_xpp_context {
    const void *thread;
    unsigned int mode, interrupts, core;
};
/* ThreadX SMP cores the target's per-core arrays cover. The X-T20 has two; the X-Pro3's kernel
 * indexes them with MPIDR & 3 (0x401a0, 0x402f4). A context on a core past the limit is unknown. */
#ifndef XPP_CONTEXT_CORES
#define XPP_CONTEXT_CORES 2u
#endif
extern void *volatile tx_current_threads[];
extern const volatile unsigned int tx_interrupt_states[];

static inline int FM_xpp_context_current(struct FM_xpp_context *context)
{
    unsigned int core, cpsr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(core));
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    core &= 255;
    if(core>=XPP_CONTEXT_CORES) return 0;
    context->thread=tx_current_threads[core];
    context->mode=cpsr&31;
    context->interrupts=tx_interrupt_states[core];
    context->core=core;
    return 1;
}

static inline int FM_xpp_context_equal(const struct FM_xpp_context *a,
                                       const struct FM_xpp_context *b)
{
    if(a->thread!=b->thread || a->mode!=b->mode || a->interrupts!=b->interrupts) return 0;
    return (a->thread && !a->interrupts && a->mode!=0x12 && a->mode!=0x11) || a->core==b->core;
}
#endif
