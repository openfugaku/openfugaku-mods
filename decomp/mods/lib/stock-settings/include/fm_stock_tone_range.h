/* DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE as one owner holds them
 * together (D RANGE PRIORITY). Values are the keys of stock's own menu. All
 * calls run on stock's UI task except where noted. */
#ifndef FM_STOCK_TONE_RANGE_H
#define FM_STOCK_TONE_RANGE_H

#include <stdbool.h>
#include <stdint.h>

enum FM_StockToneRange {
    FM_STOCK_TONE_RANGE_DYNAMIC_RANGE,
    FM_STOCK_TONE_RANGE_HIGHLIGHT,
    FM_STOCK_TONE_RANGE_SHADOW,
    FM_STOCK_TONE_RANGE_COUNT,
};

int FM_StockToneRange_read(enum FM_StockToneRange setting);
void FM_StockToneRange_apply(enum FM_StockToneRange setting, int key);
/* Whether stock allows the key now, whoever holds the setting. True where
 * stock's own setter decides. */
bool FM_StockToneRange_available(enum FM_StockToneRange setting, int key);
/* The key of the softest tone stock's menu offers (-2). */
int FM_StockToneRange_softestTone(void);
/* The largest tone key stock's menu has. */
int FM_StockToneRange_lastTone(void);
/* The setting a number of the body's stock settings names, or COUNT. */
enum FM_StockToneRange FM_StockToneRange_named(unsigned int stock_setting);

/* Start once, when the screen comes on. While `held` answers nonzero stock
 * shows the three rows disabled. `moved` runs after stock applied another
 * setting or reloaded a profile, either of which can change the three; a body
 * whose stock leaves them alone never calls it. With `open_row` the DYNAMIC
 * RANGE row itself stays open. False when stock refused the hold. */
bool FM_StockToneRange_start(int (*held)(void), void (*moved)(void), bool open_row);
/* Artwork a held row shows in place of its value; 0 for none. */
void FM_StockToneRange_setReason(uint32_t artwork);
/* Artwork of stock's DYNAMIC RANGE row, or 0. */
uint32_t FM_StockToneRange_rowArtwork(void);

/* Run `change` where the UI task's stack is shallow enough for a stock
 * application: now, or from its own UI message. */
void FM_StockToneRange_commit(void (*change)(void));
/* Ask the UI task, from any task, to run `work`: 0 when it will. */
int FM_StockToneRange_post(void (*work)(void));

#endif
