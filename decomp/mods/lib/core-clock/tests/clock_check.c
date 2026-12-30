/* core-clock/xp5 over a made-up stock clock manager with the X-E5's own
 * level table and clock description: when the hold begins, what ends it, and
 * that an entry somebody else changed is left alone. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "core_clock_xp5_target.generated.h"
#include "fm_core_clock.h"

enum { CLOCK = 0x77, CLIENTS = 73, CLIENT = 0x2c, FULL = 0x101, REST = 0x111, RELEASED = 0x1ff, LIMIT = 600000 };

uint32_t stock_votes[CLIENTS * (CLOCK + 1)];
struct ClockLevel stock_levels[24];
struct ClockDescription stock_description;
struct Temperature stock_temperatures[6];
uint16_t stock_processor;

static uint32_t *const row = stock_votes + CLIENTS * CLOCK;
static uint32_t votes, last_level;
static int answer, ignored;

_Static_assert(offsetof(struct ClockDescription, start) == 0x10c && sizeof(struct Temperature) == 0x18, "stock's layouts");

static uint32_t word_of(uint32_t vote)
{
    for (int i = 0; i < 33; ++i)
        if (stock_description.codes[i].vote == vote) return stock_description.codes[i].word;
    assert(!"a vote the clock's description knows");
    return 0;
}

int stock_vote(uint32_t client, uint32_t level)
{
    assert(client == CLIENT && level < 24);
    ++votes;
    last_level = level;
    if (!ignored) row[client] = word_of(stock_levels[level].vote);
    return answer;
}

int stock_read(uint32_t divider, uint32_t *word)
{
    assert(divider == 2);
    *word = 0x107;
    return 0;
}

static void start(void)
{
    static const uint32_t words[24] = {0x101, 0x102, 0x103, 0x104, 0x105, 0x106, 0x107, 0x108, 0x109, 0x10a, 0x10b, 0x10c,
                                       0x10d, 0x10e, 0x10f, 0x110, 0x111, 0x112, 0x113, 0x118, 0x120, 0x131, 0x163, 0x1ff};
    memset(stock_votes, 0, sizeof stock_votes);
    memset(stock_temperatures, 0, sizeof stock_temperatures);
    stock_description.divider = 2;
    stock_description.codes[0] = (struct ClockCode){0x830000, 0};
    for (int i = 0; i < 32; ++i)
        stock_description.codes[i + 1] = i < 24 ? (struct ClockCode){CLOCK << 16 | (i + 1), words[i]} : (struct ClockCode){0x830000, 0};
    stock_description.start = CLOCK << 16 | 0x11;
    for (uint32_t i = 0; i < 24; ++i) stock_levels[i] = (struct ClockLevel){i, CLOCK << 16 | (i + 1)};
    for (int i = 0; i < CLIENTS; ++i) row[i] = REST;
    for (int i = 0; i < 6; ++i) stock_temperatures[i].computed = stock_temperatures[i].told = 1;
    row[0x1d] = 0x107;
    stock_processor = 412;
    votes = 0;
    last_level = 99;
    answer = ignored = 0;
    FM_CoreClock_testHeat = 0;
}

static void held(uint32_t now)
{
    start();
    FM_CoreClock_begin(1, 0, now);
    assert(FM_CoreClock_log()->vote == FM_CORE_CLOCK_HELD && row[CLIENT] == FULL && votes == 1 && last_level == 0);
}

/* The hold is over, given back by one vote, and nothing later votes again. */
static void given_back(uint32_t why, uint32_t milliseconds)
{
    const struct FM_CoreClockLog *log = FM_CoreClock_log();
    assert(log->vote == FM_CORE_CLOCK_RELEASED && log->why == why && log->held_ms == milliseconds);
    assert(votes == 2 && last_level == 0x17 && row[CLIENT] == RELEASED && log->entry[2] == RELEASED);
    FM_CoreClock_watch(90, 5000000);
    FM_CoreClock_end(5000001);
    assert(votes == 2 && log->why == why && log->held_ms == milliseconds);
}

static void the_whole_work(void)
{
    const struct FM_CoreClockLog *log = FM_CoreClock_log();
    start();
    FM_CoreClock_begin(1, 1, 1000);
    FM_CoreClock_watch(10, 2000);
    assert(!(log->looked & 2u));
    FM_CoreClock_watch(50, 3000);
    FM_CoreClock_end(4000);
    given_back(FM_CORE_CLOCK_END, 3000);
    assert(log->looked == 15 && log->word[0] == 0x107 && log->word[1] == FULL && log->word[2] == FULL && log->word[3] == 0x107);
    assert(log->reg[0] == 0x107 && log->heat == 0 && log->heat_processor[0] == 412);
    /* The next merge takes an entry our own release left. */
    votes = 0;
    FM_CoreClock_begin(1, 0, 6000000);
    assert(log->vote == FM_CORE_CLOCK_HELD && votes == 1);
    FM_CoreClock_end(6000001);
    given_back(FM_CORE_CLOCK_END, 1);
}

/* Any sensor, by the level computed or the one told. */
static void heat_ends_it(void)
{
    for (int sensor = 0; sensor < 6; ++sensor)
        for (int told = 0; told < 2; ++told) {
            held(100);
            FM_CoreClock_watch(20, 200);
            assert(votes == 1);
            *(told ? &stock_temperatures[sensor].told : &stock_temperatures[sensor].computed) = 2 + (uint32_t)told;
            FM_CoreClock_watch(30, 350);
            assert(FM_CoreClock_log()->heat == 2u + (uint32_t)told && FM_CoreClock_log()->heat_most == 2u + (uint32_t)told);
            given_back(FM_CORE_CLOCK_HEAT, 250);
        }
    start();
    stock_temperatures[4].computed = 2; /* warm before it begins: not asked */
    FM_CoreClock_begin(1, 0, 100);
    FM_CoreClock_watch(50, 200);
    FM_CoreClock_end(300);
    assert(votes == 0 && row[CLIENT] == REST && FM_CoreClock_log()->why == FM_CORE_CLOCK_HEAT);
}

static void the_limit_ends_it(void)
{
    const uint32_t from = UINT32_MAX - 1000u; /* the milliseconds wrap meanwhile */
    held(from);
    FM_CoreClock_watch(40, from + LIMIT);
    assert(votes == 1 && row[CLIENT] == FULL);
    FM_CoreClock_watch(41, from + LIMIT + 1u);
    given_back(FM_CORE_CLOCK_LONG, LIMIT + 1);
}

/* The entry changed without us: whoever wrote it keeps it. */
static void anothers_entry_is_left(void)
{
    for (int at_end = 0; at_end < 2; ++at_end) {
        const struct FM_CoreClockLog *log = FM_CoreClock_log();
        held(100);
        row[CLIENT] = 0x105;
        stock_temperatures[0].told = 4; /* not even heat takes it from them */
        if (!at_end) FM_CoreClock_watch(30, 400);
        FM_CoreClock_end(400);
        FM_CoreClock_watch(60, 700000);
        assert(log->vote == FM_CORE_CLOCK_CLASH && log->entry[2] == 0x105 && log->held_ms == 300);
        assert(votes == 1 && row[CLIENT] == 0x105);
    }
}

static void refused(uint32_t outcome, uint32_t asked)
{
    FM_CoreClock_begin(1, 0, 100);
    assert(FM_CoreClock_log()->vote == outcome);
    FM_CoreClock_watch(50, 200);
    FM_CoreClock_end(300);
    assert(FM_CoreClock_log()->vote == outcome && votes == asked);
}

static void not_begun(void)
{
    start();
    FM_CoreClock_begin(0, 0, 100);
    FM_CoreClock_watch(50, 200);
    FM_CoreClock_end(300);
    assert(FM_CoreClock_log()->vote == FM_CORE_CLOCK_NOT_ASKED && votes == 0 && FM_CoreClock_log()->looked == 15);

    start();
    row[CLIENT] = 0x105;
    refused(FM_CORE_CLOCK_NOT_FREE, 0);
    start();
    stock_levels[0].vote = CLOCK << 16 | 2;
    refused(FM_CORE_CLOCK_TABLES, 0);
    start();
    stock_description.divider = 3;
    refused(FM_CORE_CLOCK_TABLES, 0);
    start();
    answer = -1, ignored = 1;
    refused(FM_CORE_CLOCK_REFUSED, 1);
    start();
    ignored = 1;
    refused(FM_CORE_CLOCK_NOT_TAKEN, 1);
    start();
    answer = -1; /* an error, and the entry is ours all the same: given back */
    refused(FM_CORE_CLOCK_REFUSED, 2);
    assert(row[CLIENT] == RELEASED);
}

int main(void)
{
    the_whole_work();
    heat_ends_it();
    the_limit_ends_it();
    anothers_entry_is_left();
    not_begun();
    puts("core-clock xp5: OK");
    return 0;
}
