#include "x70mod.h"
#include "x70_cycle_counter.h"

X70_SHARED static volatile unsigned int owner, control, enables, counter;
X70_SHARED static volatile unsigned int overflow, started, divisor, changed;
X70_SHARED static volatile int active, available, snapshot_valid;

static unsigned int cpu(void)
{
    unsigned int value;
    __asm__ volatile("mrc p14,0,%0,c2,c0,0" : "=r"(value));
    return value;
}

int x70_cycles_begin(void)
{
    unsigned int interrupts;
    if (active) return -73;
    available = 0;
    owner = cpu();
    changed = 0;
    divisor = 0;
    __asm__ volatile("mrc p15,0,%0,c9,c12,0" : "=r"(control));
    __asm__ volatile("mrc p15,0,%0,c9,c12,1" : "=r"(enables));
    __asm__ volatile("mrc p15,0,%0,c9,c14,1" : "=r"(interrupts));
    __asm__ volatile("mrc p15,0,%0,c9,c12,3" : "=r"(overflow));
    counter = x70_cycles_read_local();
    snapshot_valid = 1;

    /* Do not enable a disabled PMU while somebody else's event counters are
     * enabled, or start the cycle counter with its overflow interrupt armed. */
    if (!(control & 1) && (enables & 0x7fffffffu)) return -74;
    if ((!(control & 1) || !(enables & 0x80000000u)) &&
        (interrupts & 0x80000000u)) return -75;

    if (!(control & 1) || !(enables & 0x80000000u)) {
        unsigned int bit = 0x80000000u;
        unsigned int enabled = (control | 1) & ~6u;
        __asm__ volatile("mcr p15,0,%0,c9,c12,1\n\tisb" :: "r"(bit) : "memory");
        __asm__ volatile("mcr p15,0,%0,c9,c12,0\n\tisb" :: "r"(enabled) : "memory");
        changed = 1;
    }

    started = x70_cycles_read_local();
    divisor = control & 8 ? 64 : 1;
    active = available = 1;
    return 0;
}

unsigned int x70_cycles_sample(void)
{
    if (!active || !available) return 0;
    if (cpu() != owner) {
        available = 0;
        divisor = 0;
        return 0;
    }
    return x70_cycles_read_local() - started;
}

unsigned int x70_cycles_finish(void)
{
    unsigned int elapsed = x70_cycles_sample();
    if (!active || cpu() != owner) return elapsed;
    if (changed) {
        unsigned int bit = 0x80000000u;
        unsigned int restored = control & ~6u;
        if (!(enables & bit))
            __asm__ volatile("mcr p15,0,%0,c9,c12,2\n\tisb" :: "r"(bit) : "memory");
        __asm__ volatile("mcr p15,0,%0,c9,c12,0\n\tisb" :: "r"(restored) : "memory");
        __asm__ volatile("mcr p15,0,%0,c9,c13,0\n\tisb" :: "r"(counter) : "memory");
        if (!(overflow & bit))
            __asm__ volatile("mcr p15,0,%0,c9,c12,3\n\tisb" :: "r"(bit) : "memory");
    }
    active = 0;
    available = 0;
    return elapsed;
}

int x70_cycles_verify(void)
{
    unsigned int current_control, current_enables;
    if (active || !snapshot_valid || cpu() != owner) return -70;
    __asm__ volatile("mrc p15,0,%0,c9,c12,0" : "=r"(current_control));
    __asm__ volatile("mrc p15,0,%0,c9,c12,1" : "=r"(current_enables));
    if (current_control != control || current_enables != enables) return -71;
    if (!(control & 1) || !(enables & 0x80000000u)) {
        if (x70_cycles_read_local() != counter) return -72;
    }
    return 0;
}

unsigned int x70_cycles_divisor(void)
{
    return active && available ? divisor : 0;
}
