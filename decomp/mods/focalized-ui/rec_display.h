#ifndef FOCALIZED_REC_DISPLAY_H
#define FOCALIZED_REC_DISPLAY_H

struct FM_OSDItem;

/* The shooting display's indicators drawn by Focal from the camera's
 * settings, without stock's captured frame: the body builds the canvas
 * packets stock would draw, and they pass the stock display filter chain as
 * stock's own do, so mods' items show as in stock's display.
 *
 * The boot bridge: from screen-on until stock's first captured frame, the
 * shooting layer draws the indicators a body decides natively, once they
 * make the complete display; from that frame on, the same layer draws
 * stock's frame as before (StockDisplay.c), with no new show between.
 * Design and measurements: REC_DISPLAY.md. */

/* UI task, in each runtime step: read the body's inputs and decide the
 * indicators. Ends the bridge once stock's frame is drawable. */
void Focalized_recDisplayStep(void);

/* Whether the shooting layer has native indicators to show now. Any task;
 * the answer is the UI task's last step. */
int Focalized_recDisplayShown(void);

/* UI task, while Focalized_recDisplayShown: the native indicators as
 * stock's captured items, for StockDisplay.c to draw in the layer it draws
 * stock's frame in. Returns the count and the revision that names them;
 * `item` fills index `index` (below the count). */
unsigned int Focalized_recDisplayCount(unsigned int *revision);
void Focalized_recDisplayItem(unsigned int index, struct FM_OSDItem *item);

/* The body's part (rec_display_<firmware>.c). */

/* UI task: when stock is on, or entering, its standard shooting display,
 * emit with Focalized_recPacket each packet stock would draw for it now, in
 * stock's order, and return 1. Return 0 (having emitted anything or not)
 * when the display cannot be drawn whole from what the body reads. */
int Focalized_recDraw(void);

/* For Focalized_recDraw: one of stock's canvas packets, through the stock
 * display filter chain (mods move, add and withhold items as they do in
 * stock's draws), into the bridge's items. */
void Focalized_recPacket(void *packet);

/* Body: what stock's draw makes of `packet` as a captured item. 1 drawn,
 * 0 nothing to draw, -1 a packet the body cannot translate (the bridge then
 * leaves the display to stock). */
int Focalized_recItem(const void *packet, struct FM_OSDItem *item);

#endif
