#include "fm_development_strong_tone.h"
#include "fm_stock_display_range.h"
#include "fm_stock_tone_range.h"
#include "fm_tone_range.h"

_Static_assert((int)FM_TONE_RANGE_COUNT == (int)FM_STOCK_TONE_RANGE_COUNT &&
    (int)FM_TONE_RANGE_SHADOW == (int)FM_STOCK_TONE_RANGE_SHADOW, "the settings match");

static const struct FM_ToneRangeOwner *owner;
static volatile unsigned int changing;

static int held(void) { return owner && !changing && owner->holds(); }
static void moved(void) { if (owner && !changing) owner->moved(); }

bool FM_ToneRange_own(const struct FM_ToneRangeOwner *next)
{
    if (owner) return false;
    owner = next;
    return FM_StockToneRange_start(held, moved, next->open_row);
}

void FM_ToneRange_setReason(uint32_t artwork) { FM_StockToneRange_setReason(artwork); }

void FM_ToneRange_present(bool on, bool strong)
{
    FM_StockDisplay_showRangePriority(on);
    FM_Development_strongTone(strong);
}

uint32_t FM_ToneRange_rowArtwork(void) { return FM_StockToneRange_rowArtwork(); }

bool FM_ToneRange_begin(void)
{
    if (changing) return false;
    changing = 1;
    return true;
}

void FM_ToneRange_end(void) { changing = 0; }

int FM_ToneRange_read(unsigned int setting) { return FM_StockToneRange_read((enum FM_StockToneRange)setting); }

void FM_ToneRange_apply(unsigned int setting, int key)
{
    FM_StockToneRange_apply((enum FM_StockToneRange)setting, key);
}

int FM_ToneRange_available(unsigned int setting, int key)
{
    return FM_StockToneRange_available((enum FM_StockToneRange)setting, key);
}

int FM_ToneRange_softestTone(void) { return FM_StockToneRange_softestTone(); }
int FM_ToneRange_lastTone(void) { return FM_StockToneRange_lastTone(); }
unsigned int FM_ToneRange_named(unsigned int stock_setting) { return FM_StockToneRange_named(stock_setting); }
void FM_ToneRange_commit(void (*change)(void)) { FM_StockToneRange_commit(change); }
int FM_ToneRange_post(void (*work)(void)) { return FM_StockToneRange_post(work); }
