/* A collecting run of the filter chain (fm_stock_display.h).
 *
 * A continuation is the address of the next filter's slot, and the chain
 * reads only that (camera/arch/arm32/chain.S, xp5/chain). A copy of the
 * filter table whose last slot is the collector instead of the stock draw
 * therefore runs every filter exactly as stock's own draws do, and ends in
 * the caller's sink. The copy lives on the collecting task's stack for the
 * run only, so a body that never collects keeps no table. A filter that
 * must not act on a collected packet tells the runs apart by its
 * continuation: FM_StockDisplay_collecting. */
#include "fm_stock_display.h"

#include <stdint.h>

typedef void (*slot)(void *packet, const struct FM_StockDisplayChain *next);

extern const slot __x70_stock_display_filters_start[], __x70_stock_display_filters_end[];

/* Filters a body links, besides the stock draw. */
#define COLLECT_SLOTS 48u

/* The running copy's bounds; empty outside a run. */
static const slot *volatile run_first, *volatile run_last;
static FM_StockDisplaySink run_sink;
static void *run_self;

static void collect(void *packet, const struct FM_StockDisplayChain *next)
{
    (void)next;
    run_sink(run_self, packet);
}

int FM_StockDisplay_collect(void *packet, FM_StockDisplaySink sink, void *self)
{
    const unsigned int count =
        (unsigned int)(__x70_stock_display_filters_end - __x70_stock_display_filters_start);
    slot slots[COLLECT_SLOTS + 1u];
    unsigned int index;

    /* The table's last slot is the stock draw. */
    if (!sink || !count || count - 1u > COLLECT_SLOTS) return 0;
    for (index = 0; index + 1u < count; ++index) slots[index] = __x70_stock_display_filters_start[index];
    slots[count - 1u] = collect;
    run_sink = sink;
    run_self = self;
    run_first = slots;
    run_last = &slots[count - 1u];
    FM_StockDisplay_next(packet, (const struct FM_StockDisplayChain *)(const void *)slots);
    run_first = run_last = 0;
    return 1;
}

int FM_StockDisplay_collecting(const struct FM_StockDisplayChain *next)
{
    const uintptr_t at = (uintptr_t)next;
    return run_first && at >= (uintptr_t)run_first && at <= (uintptr_t)run_last;
}
