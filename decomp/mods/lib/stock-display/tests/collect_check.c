/* A collecting run: every filter runs, a filter's added packet reaches the
 * sink too, the stock draw never runs, and filters see the run only while
 * it lasts. The chain's continue is the C equivalent of chain.S. */
#include "fm_stock_display.h"

#include <stdio.h>
#include <stdlib.h>

typedef void (*slot)(void *packet, const struct FM_StockDisplayChain *next);

void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{
    const slot *at = (const slot *)(const void *)next;
    (*at)(packet, (const struct FM_StockDisplayChain *)(const void *)(at + 1));
}

static int stock_draws, collected_in_filter, stock_in_filter;

/* Withholds packet 7, adds a copy plus 100 after packet 1. */
static void edit(void *data, const struct FM_StockDisplayChain *next)
{
    int *packet = data;
    if (FM_StockDisplay_collecting(next)) ++collected_in_filter;
    else ++stock_in_filter;
    if (*packet == 7) return;
    FM_StockDisplay_next(packet, next);
    if (*packet == 1) {
        int added = *packet + 100;
        FM_StockDisplay_next(&added, next);
    }
}

static void doubled(void *data, const struct FM_StockDisplayChain *next)
{
    int copy = *(int *)data * 2;
    FM_StockDisplay_next(&copy, next);
}

static void stock(void *data, const struct FM_StockDisplayChain *next)
{
    (void)data;
    (void)next;
    ++stock_draws;
}

/* The link script's table: three slots, the last the stock draw. */
const slot fixture_filters[3] = {edit, doubled, stock};
_Static_assert(sizeof(slot) == 8, "the table bounds below count 8-byte slots");
#ifdef __APPLE__
#define SYMBOL(name) "_" #name
#else
#define SYMBOL(name) #name
#endif
__asm__(".globl " SYMBOL(__x70_stock_display_filters_start) "\n"
        ".globl " SYMBOL(__x70_stock_display_filters_end) "\n"
        ".set " SYMBOL(__x70_stock_display_filters_start) ", " SYMBOL(fixture_filters) "\n"
        ".set " SYMBOL(__x70_stock_display_filters_end) ", " SYMBOL(fixture_filters) " + 3 * 8\n");
extern const slot __x70_stock_display_filters_start[];

struct sink { int values[8]; int count; };

static void sink(void *self, const void *packet)
{
    struct sink *seen = self;
    if (seen->count < 8) seen->values[seen->count++] = *(const int *)packet;
}

static int failures;
#define CHECK(condition) do { if (!(condition)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); ++failures; } } while (0)

int main(void)
{
    struct sink seen = {0};
    int one = 1, seven = 7, three = 3;

    CHECK(FM_StockDisplay_collect(&one, sink, &seen));
    CHECK(FM_StockDisplay_collect(&seven, sink, &seen));
    CHECK(FM_StockDisplay_collect(&three, sink, &seen));
    CHECK(seen.count == 3);
    CHECK(seen.values[0] == 2 && seen.values[1] == 202 && seen.values[2] == 6);
    CHECK(stock_draws == 0);
    CHECK(collected_in_filter == 3 && stock_in_filter == 0);
    CHECK(!FM_StockDisplay_collect(&one, 0, &seen));

    /* Stock's own draw beside it: not a collecting run. */
    FM_StockDisplay_draw(&three);
    CHECK(stock_draws == 1 && stock_in_filter == 1 && seen.count == 3);
    if (failures) return EXIT_FAILURE;
    puts("stock_display_collect: ok");
    return 0;
}

void FM_StockDisplay_draw(void *packet)
{
    FM_StockDisplay_next(packet, (const struct FM_StockDisplayChain *)(const void *)__x70_stock_display_filters_start);
}
