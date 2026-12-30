/* Stock's own open files, read from its storage task's table, and a bounded wait for none.
 *
 * The storage task filecont1 keeps one table per drive of the files stock has open through it
 * (X-Processor 5 layout, found on the X-E5 1.12): a 16-bit
 * next index, then 255 entries of 0x38 bytes, each a word that is not zero while the entry is in
 * use (stock's own lookup tests that word), a second word and the path. A still being saved holds
 * one entry from its open to its close. */
#ifndef FM_CARDIO_XP5_STOCK_IDLE_H
#define FM_CARDIO_XP5_STOCK_IDLE_H

#define FM_CARDIO_XP5_STOCK_FILE_ENTRIES 255u
#define FM_CARDIO_XP5_STOCK_FILE_ENTRY_BYTES 0x38u
#define FM_CARDIO_XP5_STOCK_FILE_FIRST 4u        /* the first entry's in-use word */

/* How many entries of one drive's table are in use. */
unsigned int FM_CardioXp5_filesOpen(const volatile unsigned char *table);

/* Looks up to `limit` times, calling pause(context) between looks, and answers 1 at the first
 * `quiet` looks in a row that found no stock file open; 0 when that never happened. */
int FM_CardioXp5_waitIdle(unsigned int (*open_files)(void *context), void (*pause)(void *context),
                               void *context, unsigned int quiet, unsigned int limit);

/* When no job of ours may begin. The table shows a picture only from its open to its close, so
 * within a series stock shoots it is empty between two pictures while later ones wait in memory:
 * the series' shooter holds the SD card from its start to its end, and the hold then lasts until
 * the table was empty for FM_CARDIO_XP5_HOLD_SETTLE_MS in a row, at most FM_CARDIO_XP5_HOLD_LIMIT_MS.
 * A hold nobody lets go counts as let go after FM_CARDIO_XP5_HOLD_GIVEN_UP_MS. Outside a series a
 * file of stock's holds while it is open, for at most FM_CARDIO_XP5_HOLD_LIMIT_MS (a movie stays
 * open for its whole length). Times are a millisecond clock that wraps at 32 bits; `open` is the
 * table's count at `now`. The rules know only what a look saw: whoever keeps the hold goes on
 * looking every 100 ms while FM_CardioXp5_holdWatched says so, or a file that opened and closed
 * between two looks is taken for one that stayed open, or for none. */
#define FM_CARDIO_XP5_HOLD_SETTLE_MS 2000u
#define FM_CARDIO_XP5_HOLD_LIMIT_MS 60000u
#define FM_CARDIO_XP5_HOLD_GIVEN_UP_MS 1800000u    /* 20 pictures 15 s apart and their saving take 6 min */

struct FM_CardioXp5Hold {
    unsigned int series, settling;      /* a series is shot; it ended and stock is not quiet yet */
    unsigned int raised, released;
    unsigned int quiet_since;           /* settling: the last look that found a file open */
    unsigned int open, open_since;      /* looks in a row found one, since then */
};

void FM_CardioXp5_holdSeries(struct FM_CardioXp5Hold *hold, int on, unsigned int now);
/* 1 while the series or its settling holds. */
int FM_CardioXp5_seriesHolds(struct FM_CardioXp5Hold *hold, unsigned int now, unsigned int open);
/* 1 while the series, its settling or an open file of stock's holds. */
int FM_CardioXp5_holds(struct FM_CardioXp5Hold *hold, unsigned int now, unsigned int open);
/* 1 while the next look matters: a series or its settling, or a file open at the last look, also one
 * that holds no longer. */
int FM_CardioXp5_holdWatched(const struct FM_CardioXp5Hold *hold);

#endif
