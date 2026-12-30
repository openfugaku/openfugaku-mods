/* The stock-idle gate on the host: the table count sees every entry's in-use word and nothing
 * else, and the wait needs its quiet looks in a row, restarts them at a busy look, pauses only
 * between looks and gives up at its limit. The hold: an open file of stock's, a series, its
 * settling and their limits. */
#include "stock_idle.h"
#include "utest.h"

#include <string.h>

enum { TABLE_BYTES = 4 + 255 * 0x38 };
static unsigned char table[TABLE_BYTES + 0x38];

struct script {
    const unsigned char *busy;      /* one byte per look */
    unsigned int count, looks, pauses;
};

static unsigned int scripted(void *context)
{
    struct script *s = context;
    const unsigned int look = s->looks++;
    return look < s->count ? s->busy[look] : 0;
}

static void pause_counted(void *context)
{
    ((struct script *)context)->pauses++;
}

UTEST(stock_idle, an_empty_table_has_no_file_open)
{
    memset(table, 0, sizeof table);
    EXPECT_EQ(0u, FM_CardioXp5_filesOpen(table));
}

UTEST(stock_idle, every_entry_is_seen_by_any_byte_of_its_word)
{
    unsigned int i, byte;
    for (i = 0; i < 255; i++)
        for (byte = 0; byte < 4; byte++) {
            memset(table, 0, sizeof table);
            table[4 + i * 0x38 + byte] = 0x80;
            EXPECT_EQ(1u, FM_CardioXp5_filesOpen(table));
        }
    memset(table, 0, sizeof table);
    table[4] = 2;
    table[4 + 254 * 0x38] = 1;
    EXPECT_EQ(2u, FM_CardioXp5_filesOpen(table));
}

UTEST(stock_idle, the_index_the_other_fields_and_the_next_table_do_not_count)
{
    unsigned int i;
    memset(table, 0xff, sizeof table);
    for (i = 0; i < 255; i++)
        memset(table + 4 + i * 0x38, 0, 4);
    EXPECT_EQ(0u, FM_CardioXp5_filesOpen(table));
}

UTEST(stock_idle, a_quiet_card_passes_after_its_quiet_looks)
{
    struct script s = {0, 0, 0, 0};
    EXPECT_EQ(1, FM_CardioXp5_waitIdle(scripted, pause_counted, &s, 5, 250));
    EXPECT_EQ(5u, s.looks);
    EXPECT_EQ(4u, s.pauses);
}

UTEST(stock_idle, a_busy_look_restarts_the_quiet_run)
{
    static const unsigned char busy[] = {0, 0, 0, 0, 1, 0, 0, 1, 1};
    struct script s = {busy, sizeof busy, 0, 0};
    EXPECT_EQ(1, FM_CardioXp5_waitIdle(scripted, pause_counted, &s, 5, 250));
    EXPECT_EQ(14u, s.looks);
    EXPECT_EQ(13u, s.pauses);
}

UTEST(stock_idle, a_card_that_stays_busy_is_refused_at_the_limit)
{
    static unsigned char busy[250];
    struct script s = {busy, sizeof busy, 0, 0};
    memset(busy, 1, sizeof busy);
    EXPECT_EQ(0, FM_CardioXp5_waitIdle(scripted, pause_counted, &s, 5, 250));
    EXPECT_EQ(250u, s.looks);
    EXPECT_EQ(249u, s.pauses);
}

UTEST(stock_idle, quiet_that_comes_too_late_for_a_full_run_is_refused)
{
    static unsigned char busy[246];
    struct script s = {busy, sizeof busy, 0, 0};
    memset(busy, 1, sizeof busy);
    EXPECT_EQ(0, FM_CardioXp5_waitIdle(scripted, pause_counted, &s, 5, 250));
    s.looks = s.pauses = 0;
    s.count = 245;
    EXPECT_EQ(1, FM_CardioXp5_waitIdle(scripted, pause_counted, &s, 5, 250));
    EXPECT_EQ(250u, s.looks);
}

/* The hold: `open` is what a look at `now` found in stock's table. */
static struct FM_CardioXp5Hold hold;

UTEST(hold, a_file_of_stock_holds_while_it_is_open_and_at_most_a_minute)
{
    memset(&hold, 0, sizeof hold);
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 0xfffffff0u, 0));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 0xfffffff0u, 1));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 0xfffffff0u + 59999u, 2));       /* the clock wrapped */
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 0xfffffff0u + 60000u, 1));
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 0xfffffff0u + 60001u, 0));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 0xfffffff0u + 60002u, 1));       /* the next file counts anew */
    EXPECT_EQ(0, FM_CardioXp5_seriesHolds(&hold, 0xfffffff0u + 60002u, 1)); /* no series */
}

UTEST(hold, a_series_holds_with_an_empty_table_and_then_until_stock_was_quiet_for_two_seconds)
{
    memset(&hold, 0, sizeof hold);
    FM_CardioXp5_holdSeries(&hold, 1, 1000);
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 1000, 0));
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 500000, 0));
    FM_CardioXp5_holdSeries(&hold, 0, 500000);
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 501999, 0));
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 501999, 1));       /* a picture still being saved */
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 503998, 0));
    EXPECT_EQ(0, FM_CardioXp5_seriesHolds(&hold, 503999, 0));
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 504000, 0));
    /* Letting go twice, or without a hold, changes nothing. */
    FM_CardioXp5_holdSeries(&hold, 0, 504000);
    EXPECT_EQ(0, FM_CardioXp5_seriesHolds(&hold, 504001, 0));
}

UTEST(hold, a_new_series_while_the_last_one_settles_holds_from_its_own_start)
{
    memset(&hold, 0, sizeof hold);
    FM_CardioXp5_holdSeries(&hold, 1, 0);
    FM_CardioXp5_holdSeries(&hold, 0, 1000);
    FM_CardioXp5_holdSeries(&hold, 1, 1500);
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 100000, 0));
    FM_CardioXp5_holdSeries(&hold, 0, 100000);
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 101999, 0));
    EXPECT_EQ(0, FM_CardioXp5_seriesHolds(&hold, 102000, 0));
}

UTEST(hold, a_table_that_never_quiets_ends_the_settling_a_minute_after_the_release)
{
    unsigned int now;
    memset(&hold, 0, sizeof hold);
    FM_CardioXp5_holdSeries(&hold, 1, 0);
    FM_CardioXp5_holdSeries(&hold, 0, 5000);
    for (now = 5000; now < 65000; now += 1000)
        EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, now, 1));
    EXPECT_EQ(0, FM_CardioXp5_seriesHolds(&hold, 65000, 1));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 65000, 1));              /* the open file itself still does */
}

UTEST(hold, a_series_nobody_ends_is_let_go_after_thirty_minutes)
{
    memset(&hold, 0, sizeof hold);
    FM_CardioXp5_holdSeries(&hold, 1, 7);
    FM_CardioXp5_holdSeries(&hold, 1, 900000);                      /* raised again: still the first start */
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 7 + 1799999u, 0));
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 7 + 1800000u, 0)); /* now settling */
    EXPECT_EQ(1, FM_CardioXp5_seriesHolds(&hold, 7 + 1801999u, 0));
    EXPECT_EQ(0, FM_CardioXp5_seriesHolds(&hold, 7 + 1802000u, 0));
}

UTEST(hold, the_next_look_matters_while_anything_is_left_to_see)
{
    memset(&hold, 0, sizeof hold);
    EXPECT_EQ(0, FM_CardioXp5_holdWatched(&hold));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 0, 1));
    EXPECT_EQ(1, FM_CardioXp5_holdWatched(&hold));
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 60000, 1));      /* a movie: holds no longer, still open */
    EXPECT_EQ(1, FM_CardioXp5_holdWatched(&hold));
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 70000, 0));
    EXPECT_EQ(0, FM_CardioXp5_holdWatched(&hold));
    FM_CardioXp5_holdSeries(&hold, 1, 80000);
    EXPECT_EQ(1, FM_CardioXp5_holdWatched(&hold));
    FM_CardioXp5_holdSeries(&hold, 0, 80000);
    EXPECT_EQ(1, FM_CardioXp5_holdWatched(&hold));
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 82000, 0));
    EXPECT_EQ(0, FM_CardioXp5_holdWatched(&hold));
}

UTEST(hold, a_file_open_before_a_series_and_one_after_it_are_two)
{
    memset(&hold, 0, sizeof hold);
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 0, 1));
    FM_CardioXp5_holdSeries(&hold, 1, 100);
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 200, 0));
    FM_CardioXp5_holdSeries(&hold, 0, 70000);
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 72000, 0));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 72100, 1));
    EXPECT_EQ(1, FM_CardioXp5_holds(&hold, 132099, 1));
    EXPECT_EQ(0, FM_CardioXp5_holds(&hold, 132100, 1));
}

UTEST_MAIN()
