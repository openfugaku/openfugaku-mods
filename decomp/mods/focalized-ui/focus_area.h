#ifndef FOCALIZED_FOCUS_AREA_H
#define FOCALIZED_FOCUS_AREA_H

#include "stock_screen.h"

int Focalized_focusAreaBegin(void) __attribute__((weak));
void Focalized_focusAreaTick(void) __attribute__((weak));
void Focalized_focusAreaDraw(void) __attribute__((weak));
int Focalized_focusAreaPending(void) __attribute__((weak));
int Focalized_focusAreaUsesNativeKeys(void) __attribute__((weak));
/* Changes whenever the focus-area page would draw differently. */
unsigned int Focalized_focusAreaRevision(void) __attribute__((weak));

static inline int Focalized_focusAreaActive(void)
{
    return Focalized_focusAreaPending && Focalized_focusAreaPending();
}

static inline int Focalized_focusAreaPage(enum Focalized_StockPage page)
{
    return page == FOCALIZED_STOCK_PAGE_FOCUS_AREA || page == FOCALIZED_STOCK_PAGE_FOCUS_AREA_ZONE_TRACK;
}

#endif
