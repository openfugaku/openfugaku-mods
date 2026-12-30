#ifndef FM_STOCK_HEAP_RESERVE_H
#define FM_STOCK_HEAP_RESERVE_H

/* X-Processor 4: the contiguous bytes that must stay free in stock's 2 MiB C heap after a block x70_malloc_stock takes
 * there. Stock's graphics library allocates each box and path of a screen from that heap and loops forever when it gets
 * nothing, so a block that does not leave this much is refused, and its owner goes elsewhere.
 * 720,896 is the most a stock screen took over the shooting screen (X-S10 3.11, CUSTOM white balance; emulator);
 * 131,072 is for what the mods take beside it for one shot (the largest block: SMOOTH SKIN, 121,092).
 * lib/memory/xpp/native-heap/README.md has the measurements. */
#define FM_STOCK_HEAP_RESERVE (720896u + 131072u)

#endif
