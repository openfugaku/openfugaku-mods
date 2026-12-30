/* X-Processor 4: which UILIB parts count as an icon of the shooting display, and a part drawn with another icon: the
 * rest of its record and stock's own record stay as they were. */
#include "fm_stock_display_rec_icon.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { WORDS = 21, RESOURCE = 1, KIND = 3, ICON = 0xb, STOCK = 0xff000752, OTHER = 0xff000f21 };

volatile unsigned char ui_mode = 3;
volatile unsigned char menu_open[1];

static uint32_t drawn[WORDS];
static const struct FM_StockDisplayChain *drawn_next;

void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{
    memcpy(drawn, packet, sizeof drawn);
    drawn_next = next;
}

int main(void)
{
    uint32_t part[WORDS], stock[WORDS];
    const struct FM_StockDisplayChain *next = (const struct FM_StockDisplayChain *)(const void *)part;
    unsigned int at;
    for (at = 0; at < WORDS; ++at) part[at] = 0x1000u + at;
    part[KIND] = ICON;
    part[RESOURCE] = STOCK;

    CHECK(FM_StockDisplay_recIcon(part) == STOCK);
    menu_open[0] = 1;
    CHECK(!FM_StockDisplay_recIcon(part));
    menu_open[0] = 0;
    ui_mode = 4;                                /* playback */
    CHECK(!FM_StockDisplay_recIcon(part));
    ui_mode = 3;
    part[KIND] = 0x10;                          /* a text part */
    CHECK(!FM_StockDisplay_recIcon(part));
    part[KIND] = ICON;
    part[RESOURCE] = 0x752;                     /* a message id */
    CHECK(!FM_StockDisplay_recIcon(part));
    part[RESOURCE] = STOCK;

    memcpy(stock, part, sizeof stock);
    FM_StockDisplay_nextIcon(part, next, OTHER);
    CHECK(!memcmp(stock, part, sizeof stock));
    CHECK(drawn_next == next && drawn[RESOURCE] == OTHER);
    drawn[RESOURCE] = STOCK;
    CHECK(!memcmp(stock, drawn, sizeof stock));

    /* Another shape: the left edge and the width move, nothing else. */
    part[4] = 323u << 16 | (uint16_t)-19;
    part[6] = 30u << 16 | 60;
    memcpy(stock, part, sizeof stock);
    FM_StockDisplay_nextIconWithin(part, next, OTHER, 9, 44);
    CHECK(drawn[4] == (323u << 16 | (uint16_t)-10) && drawn[6] == (30u << 16 | 44) && drawn[RESOURCE] == OTHER);
    drawn[4] = part[4];
    drawn[6] = part[6];
    drawn[RESOURCE] = STOCK;
    CHECK(!memcmp(stock, drawn, sizeof stock));
    return 0;
}
