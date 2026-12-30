/* Cross-core lock for the arena. The X-T3 runs ThreadX SMP on four Cortex-A7 cores, so
 * masking interrupts only keeps this core's own tasks and ISRs out; the spin word
 * (LDREX/STREX through the __atomic builtins, with DMB barriers) keeps the other
 * cores out. The word lives in ordinary cached bss. The IRQ/FIQ mask comes first so
 * an ISR on the holding core can never spin on a lock its own core holds. The host
 * build has no interrupt mask and takes only the spin word. */
#ifndef FM_HEAP_ARENA_LOCK_H
#define FM_HEAP_ARENA_LOCK_H

struct fm_arena_lock {
    unsigned int word;
};

#if defined(__arm__)
static inline unsigned int fm_mask_interrupts(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(cpsr) :: "memory");
    return cpsr;
}
static inline void fm_restore_interrupts(unsigned int cpsr)
{
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}
#else
static inline unsigned int fm_mask_interrupts(void) { return 0; }
static inline void fm_restore_interrupts(unsigned int saved) { (void)saved; }
#endif

static inline unsigned int FM_arena_lock_acquire(struct fm_arena_lock *lock)
{
    unsigned int saved = fm_mask_interrupts();
    while (__atomic_exchange_n(&lock->word, 1u, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&lock->word, __ATOMIC_RELAXED)) {}
    return saved;
}

static inline void FM_arena_lock_release(struct fm_arena_lock *lock, unsigned int saved)
{
    __atomic_store_n(&lock->word, 0u, __ATOMIC_RELEASE);
    fm_restore_interrupts(saved);
}

#endif
