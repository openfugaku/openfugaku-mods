#ifndef TIMER_CLOCK_H
#define TIMER_CLOCK_H

struct timer_clock_raw {
    unsigned int tick, count, reload, control;
};
struct timer_clock_sample {
    struct timer_clock_raw raw;
    unsigned int timestamp;
    int direction; /* +1 increasing count, -1 decreasing count */
};
struct timer_clock_state {
    volatile unsigned int calibrating;
    int direction;
    struct timer_clock_raw before, after;
    volatile unsigned int has_last, last_timestamp;
};
typedef int (*timer_clock_reader)(struct timer_clock_raw *);

/* No device writes. Calibration requires four same-tick, same-mode count
 * movements agreeing in direction. Raw evidence survives an error return.
 * The timestamp is tick * counts_per_tick + in-period count, where
 * counts_per_tick is the timer counts in one raw tick unit (0 is refused). */
int timer_clock_read(struct timer_clock_state *, timer_clock_reader,
                    unsigned int counts_per_tick, struct timer_clock_sample *);
/* A free-running counter of hz counts per second as a 32-bit timestamp of
 * nominal_hz, exact for any count (hz nonzero and below 2^32); it wraps
 * like the counter scaled modulo 2^32. */
unsigned int timer_clock_nominal(unsigned long long count, unsigned long long hz,
                                 unsigned int nominal_hz);
/* The counter frequency to convert with: architectural_hz as the register
 * reports it, or fallback_hz when it reads 0 (a bootloader that never set it). */
unsigned long long timer_clock_counter_hz(unsigned long long architectural_hz,
                                          unsigned long long fallback_hz);

#endif
