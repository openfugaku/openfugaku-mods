#ifndef FOCALIZED_STOCK_DISPLAY_H
#define FOCALIZED_STOCK_DISPLAY_H

#include "x70mod.h"

/* Whether the acquired frame is one this layer draws in full: 1 while the
 * shooting layer has a stock frame to show. */
int Focalized_stockDisplayShown(void);

/* Start or keep the capture of stock's display for this layer; 1 when held.
 * Released with FM_OSDCapture_release. */
int Focalized_stockDisplayClaim(void);

/* The capture is held. */
int Focalized_stockDisplayHeld(void);
/* Give the capture back; nothing when none is held. */
void Focalized_stockDisplayRelease(void);
/* UI task, each frame step: claim or release the capture to match `wanted`,
 * take stock's newest frame for this pass, and let stock redraw what it
 * skipped once Focal stops covering it. */
void Focalized_stockDisplayStep(int wanted);

/* Whether Focal's surface shows the shooting display over stock's now. */
int Focalized_overlayCoversStock(void);

/* An open session (the menu or Q) owns the screen alone: stock's display is
 * not drawn under it, and its changes do not lay Focal out again until the
 * session closes. Any task. */
int Focalized_sessionOwnsScreen(void);

/* Stock's task, for each frame stock presents: one presented while an
 * open session owns the screen is a double UI, which fails the runtime
 * (FOCALIZED_SESSION_ERROR_STOCK_UNDER_SESSION) at the next step. */
void Focalized_stockFramePresented(void);

/* UI task, in the shooting layer's pass: raise stock's messages as a banner
 * while the acquired frame has them, and dismiss it when it has none. */
void Focalized_stockMessagesStep(void);

/* The captured stock display as the shooting layer's first child. */
void Focalized_StockDisplay(void);

/* Stock images the layer can draw in one frame. */
#define FOCALIZED_STOCK_IMAGES 4u

/* Mods' retained screen overlays, which stock blends into its own OSD frame,
 * drawn at their screen positions over the stock layer. */
void Focalized_StockOverlays(void);
#endif
