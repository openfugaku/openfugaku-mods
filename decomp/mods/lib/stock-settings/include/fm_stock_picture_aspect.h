#ifndef FM_STOCK_PICTURE_ASPECT_H
#define FM_STOCK_PICTURE_ASPECT_H

#include <stdbool.h>
#include <stdint.h>

/* Stock's own still aspect, which stock sets through IMAGE SIZE, beside a proportion a feature
 * selects. While a body's part is linked, IMAGE SIZE chooses the size alone and keeps the
 * aspect. All of these run on the UI task. */

/* Where a proportion is held once it is taken. */
enum FM_StockAspectHolder {
    FM_StockAspectHolder_NONE,       /* the camera cannot take it now */
    FM_StockAspectHolder_SELECTION,  /* the feature's selection holds it */
    FM_StockAspectHolder_CAMERA,     /* stock's setting holds it, and the selection stays at 3:2 */
};
enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height);

/* Sets stock for a still of this proportion: its own aspect, or the 3:2 that others are cropped
 * from. Called after the selection holds its part. False when stock did not take it. */
bool FM_StockPictureAspect_set(uint16_t width, uint16_t height);

/* Whether the shooting mode has a still aspect to choose; the feature's row is hidden otherwise. */
bool FM_StockPictureAspect_offered(void);

/* Where stock lists proportions itself. `selected` gives the owner's
 * selection, or false while it selects none; `chosen` tells it what was chosen in stock's list. */
struct FM_StockAspectOwner {
    bool (*selected)(uint16_t ratio[2]);
    void (*chosen)(uint16_t width, uint16_t height);
};
void FM_StockPictureAspect_bind(const struct FM_StockAspectOwner *owner);
/* The proportion stock takes stills at: its own while it is set to one, else the selection. */
void FM_StockPictureAspect_applied(uint16_t ratio[2]);

#endif
