/* X-Processor 5 (X-E5 1.12): the cores' clock at its full rate while a long computation works (the 160 MP
 * pixel-shift merge).
 *
 * The four cores run from one divider (clock 0x77 of stock's clock
 * manager: divider 2 of the first PLL bank, 996 MHz at word 0x101, 249 MHz
 * at 0x107). Stock's drivers vote for it through 0x014c9e3c(client, level):
 * a level becomes a vote by a table of 24 (level 0: the full rate, 0x17:
 * given back), the vote a word by the clock's description, the word is
 * kept in the client's entry of the clock's row of 73 (0x0223d944 +
 * 4 * (73 * clock + client)), and under the manager's lock the row's
 * smallest word is written to the divider with the bank's request. The
 * lens's exchange (client 2) asks for the full rate for a few milliseconds
 * at a time, the serial channel (client 0x1d) for a quarter; so a merge
 * runs at a quarter for most of its time.
 *
 * Here the merge is one more client, for its whole work: the same call,
 * level 0 at the start and 0x17 at the end, as a client number no code of
 * the image uses for this clock (tools/bringup/locators/xp5_core_clock.py
 * follows every vote in the image to prove it). Nothing is written
 * here but through that call: no register, no entry. Before the vote the
 * tables are compared with what the vote was built on and the entry must
 * be as stock's start left it (the word of the description's start vote)
 * or as our own release did; while held, an entry that is no longer the
 * full rate's word is another's from then on and is left alone.
 *
 * The hold ends with the merge on every way out, and before that when
 * one of stock's temperature states leaves normal (its monitor's six
 * states, read from memory) or the hold lasted LIMIT_MS; a camera that is
 * warm already is not asked at all. */
#include <stdint.h>
#include "../include/fm_core_clock.h"
#include "core_clock_xp5_target.generated.h"

enum {
    CLOCK = 0x77,
    CLIENTS = 73,
    LEVELS = 24,
    LEVEL_FULL = 0,
    LEVEL_BACK = 0x17,
    VOTE_FULL = CLOCK << 16 | 1,    /* level 0 */
    VOTE_BACK = CLOCK << 16 | 0x18, /* level 0x17 */
    CODES = 0x21,
    START_VOTE_AT = 0x10c, /* in the clock's description: the vote every entry starts with */
    LIMIT_MS = 600000,
    HEAT_SENSORS = 6,
    HEAT_STATE = 0x18,
    HEAT_HIGH = 2,
};

#define WORD32(address) (*(const volatile uint32_t *)(uintptr_t)(address))
#define FIELD(name) CORE_CLOCK_XP5_##name
#define CLIENT ((uint32_t)FIELD(CORE_CLOCK_CLIENT))
#define ROW ((uint64_t)FIELD(CORE_CLOCK_VOTES) + 4u * (uint64_t)(CLIENTS * CLOCK))

typedef int (*vote_fn)(uint32_t client, uint32_t level);
typedef int (*read_fn)(uint32_t divider, uint32_t *word);

static struct FM_CoreClockLog pc;
static uint32_t pc_held, pc_start;
volatile uint32_t FM_CoreClock_testHeat;

const struct FM_CoreClockLog *FM_CoreClock_log(void)
{
    return &pc;
}

/* Stock's temperature monitor keeps six states of 0x18 bytes (sensor, CMOS, board, external, processor,
 * battery, card): the level it computed last at +0x10 and the one it told the UI at +0x14 (its getter
 * 0x015c869c reads that), 0 not yet looked at, 1 normal, 2 high (the yellow warning), 3 power save, 4 limit.
 * The most of all twelve words when it is 2 or more, else 0; a test's value first.  Plain memory. */
uint32_t FM_CoreClock_heat(void)
{
    const uint64_t states = FIELD(CORE_CLOCK_HEAT_STATES);
    uint32_t i, most = 0;
    if (FM_CoreClock_testHeat) return FM_CoreClock_testHeat;
    for (i = 0; i < (uint32_t)HEAT_SENSORS; ++i) {
        const uint32_t computed = WORD32(states + (uint64_t)HEAT_STATE * i + 0x10u), told = WORD32(states + (uint64_t)HEAT_STATE * i + 0x14u);
        if (computed > most) most = computed;
        if (told > most) most = told;
    }
    return most >= (uint32_t)HEAT_HIGH ? most : 0u;
}

static void heat_look(uint32_t k)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)HEAT_SENSORS; ++i)
        pc.heat_level[k][i] = (uint8_t)WORD32((uint64_t)FIELD(CORE_CLOCK_HEAT_STATES) + (uint64_t)HEAT_STATE * i + 0x10u);
    pc.heat_processor[k] = *(const volatile uint16_t *)(uintptr_t)FIELD(CORE_CLOCK_HEAT_PROCESSOR);
}

static uint32_t vote_of(uint32_t level)
{
    const uint64_t table = FIELD(CORE_CLOCK_LEVELS);
    uint32_t i;
    for (i = 0; i < (uint32_t)LEVELS; ++i)
        if (WORD32(table + 8u * i) == level) return WORD32(table + 8u * i + 4u);
    return 0;
}

static uint32_t word_of(uint32_t vote)
{
    const uint64_t description = FIELD(CORE_CLOCK_DESCRIPTION);
    uint32_t i;
    for (i = 0; i < (uint32_t)CODES; ++i)
        if (WORD32(description + 4u + 8u * i) == vote) return WORD32(description + 8u + 8u * i);
    return 0;
}

static uint32_t entry(void)
{
    return WORD32(ROW + 4u * CLIENT);
}

/* The row's smallest word that is not 0, as stock's combiner takes it. */
static uint32_t smallest(void)
{
    uint32_t i, least = 0;
    for (i = 0; i < (uint32_t)CLIENTS; ++i) {
        const uint32_t word = WORD32(ROW + 4u * i);
        if (word && (!least || word < least)) least = word;
    }
    return least;
}

static void look(uint32_t k)
{
    pc.word[k] = smallest();
    if (pc.read) {
        uint32_t word = 0;
        pc.reg_status[k] = ((read_fn)(uintptr_t)FIELD(CORE_CLOCK_READ))(FIELD(CORE_CLOCK_DIVIDER), &word);
        pc.reg[k] = word;
    }
    pc.looked |= 1u << k;
}

static void give_back(uint32_t why, uint32_t now)
{
    if (!pc_held) return;
    look(2);
    pc.release_status = ((vote_fn)(uintptr_t)FIELD(CORE_CLOCK_VOTE))(CLIENT, LEVEL_BACK);
    pc_held = 0;
    pc.entry[2] = entry();
    pc.vote = FM_CORE_CLOCK_RELEASED;
    pc.why = why;
    pc.held_ms = now - pc_start;
    pc.heat = FM_CoreClock_heat();
    heat_look(1);
    look(3);
}

void FM_CoreClock_begin(uint32_t vote, uint32_t read, uint32_t now)
{
    uint32_t i;
    if (pc_held) return; /* never: a merge ends its hold before it returns */
    for (i = 0; i < sizeof pc; ++i) ((volatile uint8_t *)&pc)[i] = 0;
    pc.asked = vote != 0u;
    pc.read = read != 0u;
    pc.client = CLIENT;
    pc.full = word_of(VOTE_FULL);
    pc.released = word_of(VOTE_BACK);
    pc.rest = word_of(WORD32((uint64_t)FIELD(CORE_CLOCK_DESCRIPTION) + START_VOTE_AT));
    pc.entry[0] = pc.entry[1] = pc.entry[2] = entry();
    pc.heat = pc.heat_most = FM_CoreClock_heat();
    heat_look(0), heat_look(1);
    look(0);
    if (!vote) return;
    if (CLIENT >= (uint32_t)CLIENTS || WORD32(FIELD(CORE_CLOCK_DESCRIPTION)) != (uint32_t)FIELD(CORE_CLOCK_DIVIDER) ||
        vote_of(LEVEL_FULL) != (uint32_t)VOTE_FULL || vote_of(LEVEL_BACK) != (uint32_t)VOTE_BACK || !pc.full || !pc.rest ||
        !pc.released || pc.full >= pc.rest || pc.rest > pc.released) {
        pc.vote = FM_CORE_CLOCK_TABLES;
        return;
    }
    if (pc.entry[0] != pc.rest && pc.entry[0] != pc.released) {
        pc.vote = FM_CORE_CLOCK_NOT_FREE;
        return;
    }
    if (pc.heat) { /* warm already: not begun */
        pc.vote = FM_CORE_CLOCK_RELEASED;
        pc.why = FM_CORE_CLOCK_HEAT;
        return;
    }
    pc.vote_status = ((vote_fn)(uintptr_t)FIELD(CORE_CLOCK_VOTE))(CLIENT, LEVEL_FULL);
    pc.entry[1] = entry();
    if (pc.vote_status || pc.entry[1] != pc.full) {
        /* what the call left of ours is given back by the same call; another word is not ours */
        if (pc.entry[1] == pc.full) pc.release_status = ((vote_fn)(uintptr_t)FIELD(CORE_CLOCK_VOTE))(CLIENT, LEVEL_BACK);
        pc.entry[2] = entry();
        pc.vote = pc.vote_status ? FM_CORE_CLOCK_REFUSED : FM_CORE_CLOCK_NOT_TAKEN;
        return;
    }
    pc_held = 1;
    pc_start = now;
    pc.vote = FM_CORE_CLOCK_HELD;
}

void FM_CoreClock_watch(uint32_t percent, uint32_t now)
{
    const uint32_t heat = FM_CoreClock_heat();
    pc.heat_looks += 1u;
    if (heat > pc.heat_most) pc.heat_most = heat;
    if (!(pc.looked & 2u) && percent >= 50u) look(1);
    if (!pc_held) return;
    if (entry() != pc.full) {
        pc_held = 0;
        pc.entry[2] = entry();
        pc.vote = FM_CORE_CLOCK_CLASH;
        pc.held_ms = now - pc_start;
        return;
    }
    if (heat) give_back(FM_CORE_CLOCK_HEAT, now);
    else if (now - pc_start > (uint32_t)LIMIT_MS) give_back(FM_CORE_CLOCK_LONG, now);
}

void FM_CoreClock_end(uint32_t now)
{
    if (pc_held && entry() != pc.full) {
        pc_held = 0;
        pc.entry[2] = entry();
        pc.vote = FM_CORE_CLOCK_CLASH;
        pc.held_ms = now - pc_start;
    }
    if (pc_held) give_back(FM_CORE_CLOCK_END, now);
    else if (!(pc.looked & 8u)) heat_look(1), look(2), look(3);
}
