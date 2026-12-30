/* The owner's own changes neither hold the rows nor prompt it again: stock
 * that keeps DR100 for DR AUTO reports every application, and enforcing for
 * each would never end. */
#include <assert.h>
#include <stddef.h>
#include "fm_development_strong_tone.h"
#include "fm_stock_display_range.h"
#include "fm_stock_tone_range.h"
#include "fm_tone_range.h"

static int (*held)(void);
static void (*moved)(void);
static int on, enforced, value, shown, strong;

int FM_StockToneRange_read(enum FM_StockToneRange setting) { assert(setting == FM_STOCK_TONE_RANGE_SHADOW); return value; }
void FM_StockToneRange_apply(enum FM_StockToneRange setting, int key)
{
    assert(setting == FM_STOCK_TONE_RANGE_SHADOW && !held());
    value = key;
    moved(); /* a provider that reports even the owner's change */
}
bool FM_StockToneRange_available(enum FM_StockToneRange setting, int key) { return !setting && key < 3; }
int FM_StockToneRange_softestTone(void) { return 4; }
int FM_StockToneRange_lastTone(void) { return 6; }
enum FM_StockToneRange FM_StockToneRange_named(unsigned int setting) { return (enum FM_StockToneRange)setting; }
bool FM_StockToneRange_start(int (*is_held)(void), void (*on_moved)(void), bool open_row)
{
    held = is_held;
    moved = on_moved;
    return open_row;
}
void FM_StockToneRange_setReason(uint32_t artwork) { (void)artwork; }
uint32_t FM_StockToneRange_rowArtwork(void) { return 7; }
void FM_StockToneRange_commit(void (*change)(void)) { change(); }
int FM_StockToneRange_post(void (*work)(void)) { work(); return 0; }
void FM_StockDisplay_showRangePriority(bool priority) { shown = priority; }
void FM_Development_strongTone(bool step) { strong = step; }

static int holds(void) { return on; }
static void enforce(void)
{
    ++enforced;
    assert(FM_ToneRange_begin());
    FM_ToneRange_apply(FM_TONE_RANGE_SHADOW, 4);
    FM_ToneRange_end();
}

int main(void)
{
    static const struct FM_ToneRangeOwner owner = {holds, enforce, true}, other = {holds, enforce, true};
    assert(FM_ToneRange_own(&owner) && !FM_ToneRange_own(&other));
    assert(!held());
    on = 1;
    assert(held());
    moved();
    assert(enforced == 1 && FM_ToneRange_read(FM_TONE_RANGE_SHADOW) == 4 && held());
    assert(FM_ToneRange_begin() && !FM_ToneRange_begin() && !held());
    moved();
    assert(enforced == 1);
    FM_ToneRange_end();
    assert(held());
    assert(FM_ToneRange_available(FM_TONE_RANGE_DYNAMIC_RANGE, 2) && !FM_ToneRange_available(FM_TONE_RANGE_DYNAMIC_RANGE, 3));
    FM_ToneRange_present(true, false);
    assert(shown && !strong);
    return 0;
}
