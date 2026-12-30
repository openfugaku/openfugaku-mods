#ifndef FM_CORE_CLOCK_H
#define FM_CORE_CLOCK_H

/* The processor cores' clock held at its full rate while a long computation runs (the 160 MP pixel-shift merge
 * first): one vote of stock's own, as a client stock never uses, given back on every way out, before that when
 * the camera gets warm or the hold lasts too long. Nothing is written but through stock's vote. */

#include <stdint.h>

/* struct FM_CoreClockLog.vote: what became of the vote. */
enum {
    FM_CORE_CLOCK_NOT_ASKED = 0, /* the caller did not ask for the vote: the words are only looked at */
    FM_CORE_CLOCK_RELEASED = 1,  /* voted, held and given back */
    FM_CORE_CLOCK_HELD = 2,      /* voted and still held (never in a log: the log is written after the end) */
    FM_CORE_CLOCK_TABLES = 3,    /* stock's level table or the clock's description is not what the vote was built on */
    FM_CORE_CLOCK_NOT_FREE = 4,  /* the client's entry is not as stock's start or our own release left it */
    FM_CORE_CLOCK_REFUSED = 5,   /* stock's vote answered with an error (status) */
    FM_CORE_CLOCK_NOT_TAKEN = 6, /* stock's vote answered 0 and the entry is not the full rate's word */
    FM_CORE_CLOCK_CLASH = 7,     /* while held, the entry changed without us: left as found, not released */
};
/* .why: what ended the hold. */
enum {
    FM_CORE_CLOCK_END = 1,  /* the merge's end, whatever its verdict */
    FM_CORE_CLOCK_HEAT = 2, /* stock's temperature state left normal */
    FM_CORE_CLOCK_LONG = 3, /* held longer than the limit */
};
enum { FM_CORE_CLOCK_LOOKS = 4 }; /* before the vote, at half of the merge, before the release, after it */
struct FM_CoreClockLog {
    uint32_t asked, vote, why, client;
    int32_t vote_status, release_status;
    uint32_t full, rest, released;         /* the words of the full rate, of an entry never voted, of one given back */
    uint32_t entry[3];                     /* the client's entry before the vote, while held, after the release */
    uint32_t word[FM_CORE_CLOCK_LOOKS];      /* the smallest word of the clock's votes: what stock's combiner wrote last */
    uint32_t looked;                       /* bit k: look k was made */
    uint32_t read;                         /* the divider's register is read through stock's reader too (CLOCKREAD=1) */
    uint32_t reg[FM_CORE_CLOCK_LOOKS];
    int32_t reg_status[FM_CORE_CLOCK_LOOKS];
    uint32_t held_ms, heat, heat_most, heat_looks; /* the hold's time; stock's temperature state at its end, its most, looks */
    uint8_t heat_level[2][6];                      /* the six sensors' levels before the vote and at the end */
    uint16_t heat_processor[2];                    /* stock's kept processor temperature then, 0.1 degrees C */
};

/* Before the merge's work, on its task. `vote`: ask stock's own vote of the cores' clock for the full rate as
 * a client stock never uses; `read`: also read the divider's register through stock's reader at every look.
 * Without `vote` the looks are still made. `now` in milliseconds. */
void FM_CoreClock_begin(uint32_t vote, uint32_t read, uint32_t now);
/* While the merge works (its task, at every progress call): the look at half of it, and the hold given up
 * when the camera says it is warm, when it lasted too long, or when the entry is no longer ours. */
void FM_CoreClock_watch(uint32_t percent, uint32_t now);
/* After the merge, on every way out: the vote given back if it is held. */
void FM_CoreClock_end(uint32_t now);
const struct FM_CoreClockLog *FM_CoreClock_log(void);
/* Stock's temperature state as the watch reads it: 0 normal, else the highest level of its sensors (2 high,
 * 3 power save, 4 limit). */
uint32_t FM_CoreClock_heat(void);

/* Not 0: taken for stock's temperature level (tests). */
extern volatile uint32_t FM_CoreClock_testHeat;

#endif
