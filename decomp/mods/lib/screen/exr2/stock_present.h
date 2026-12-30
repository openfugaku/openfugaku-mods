/* When the frame of stock's that the compositor presents is drawn. Pure
 * policy: the compositor supplies stock's events and sends the message.
 *
 * Stock updates its display's scene on UILIB and renders on VGLIB. A frame
 * drawn during an update shows the scene half-updated, so the compositor's
 * waits for the update's end. It waits for one update: with stock updating
 * again by then, it is drawn as stock's own render is, whatever the scene
 * does meanwhile. A frame that failed is presented after the next update,
 * which may render nothing itself: the panel would keep the closed layer's
 * last frame. */
#ifndef STOCK_PRESENT_H
#define STOCK_PRESENT_H

struct StockPresent {
    /* Stock is updating its scene; a frame is presented at its end; a frame
     * has waited for an update's end. */
    volatile unsigned int updating, owed, waited;
};

/* VGLIB: 1 when the frame waits for the running update. */
static inline int StockPresent_waits(struct StockPresent *present)
{
    if (!present->updating || present->waited) {
        present->waited = 0;
        return 0;
    }
    present->owed = present->waited = 1;
    return 1;
}

/* UILIB: stock's update ended. 1 when the frame is presented now. */
static inline int StockPresent_updated(struct StockPresent *present)
{
    present->updating = 0;
    __sync_synchronize();
    return __sync_lock_test_and_set(&present->owed, 0) != 0;
}

#endif
