#ifndef FM_STOCK_DISPLAY_IMAGE_H
#define FM_STOCK_DISPLAY_IMAGE_H

/* Pictures of a mod's own on stock's display, kept and composed by stock's
 * display task with everything stock draws: for a mod that renders pixels
 * itself. */

#include <stdint.h>

/* One pixel: red in the high byte, then green, blue and alpha, as stock's
 * own pictures of this kind are stored. Alpha blends over what is below. */
#define FM_STOCK_DISPLAY_IMAGE_PIXEL(red, green, blue, alpha) \
    ((uint32_t)(red) << 24 | (uint32_t)(green) << 16 | (uint32_t)(blue) << 8 | (uint32_t)(alpha))

struct FM_StockDisplayImagePlace {
    /* Where the picture is shown, in the logical units of the display stock
     * is drawing; a shown size other than the picture's scales it. */
    int16_t left, top;
    uint16_t shown_width, shown_height;
    /* Stock's display layers are drawn from the highest number to 0, so a
     * lower layer is on top. */
    uint8_t layer;
    /* Within a layer stock draws in the order of creation, so an item stock
     * creates later would cover the picture. Nonzero keeps the picture
     * above every other item of its layer, whenever that was created, for
     * as long as the picture exists: each time stock composes its display
     * it draws these pictures last of their layer, in the order of their
     * creation. At most FM_STOCK_DISPLAY_IMAGES_ON_TOP exist at a time; a
     * create beyond that is refused, as is every one in a build without
     * the part that orders them. */
    uint8_t on_top;
};

#define FM_STOCK_DISPLAY_IMAGES_ON_TOP 34

/* Show width by height pixels, top row first, at place. Stock copies the
 * pixels before this returns, so the caller's buffer is free again, and
 * keeps showing the picture across its display updates until it is
 * destroyed. Returns the picture, or 0 when stock refuses. pixels are below
 * 4 GiB and 16-byte aligned. Only on stock's display task. */
void *FM_StockDisplay_imageCreate(const uint32_t *pixels, uint16_t width, uint16_t height,
                                  const struct FM_StockDisplayImagePlace *place);
/* Remove a picture FM_StockDisplay_imageCreate returned. Only on stock's
 * display task. */
void FM_StockDisplay_imageDestroy(void *image);

/* New pixels for a picture FM_StockDisplay_imageCreate returned, in place:
 * no picture is created or destroyed, stock holds no second copy, and the
 * picture keeps its place and its order among stock's items. width and
 * height are the ones it was created with. Stock copies the pixels before
 * this returns, between two of its compositions, never during one, and
 * shows them with its next composition: the one that ends the display
 * update under way, or the one FM_StockDisplay_imagesCompose asks for.
 * Returns 0, or -1 for no picture or one stock holds no image for. Only on
 * stock's display task; it waits while stock composes. */
int FM_StockDisplay_imageUpdate(void *image, const uint32_t *pixels, uint16_t width,
                                uint16_t height);

/* Pictures changed outside a display update (on a key, a timer) reach the
 * screen when stock next composes, which without this is the end of its
 * next display update, whenever that comes. This asks now, the way stock's
 * display task does at the end of an update: it waits for a composition under way, then starts one and
 * returns while that runs. Inside a display update it leaves the asking to
 * the end of the update. Returns 1 when it asked, 0 when the update under
 * way will. Only on stock's display task, where it may sleep. */
int FM_StockDisplay_imagesCompose(void);

/* FM_StockDisplay_imagesCompose is for one request after a change: it may
 * wait for the composition under way. Asked turn after turn it takes every
 * free moment, and stock's own display update, which waits for the same
 * moment on another task, never gets one: stock then neither changes its
 * output nor finishes a power off. A caller that asks again and again (an
 * animation, a session that draws at every composition) asks with this
 * one, which never waits. It asks only when stock is free: no composition
 * under way, no display update of stock's under way or waiting, and
 * stock's display not ended; and it holds stock's update back only for
 * the asking itself. Returns 1 when it asked, 0 when not now: the caller
 * lets stock's messages run and comes back (one request per turn of the
 * task, never a loop). After stock ended its display both requests answer
 * 0 for good. Only on stock's display task. */
int FM_StockDisplay_imagesComposeIfFree(void);

/* How many times stock has started composing its display since the mod
 * was installed, for checks and measurements; 0 in a build without the
 * part that orders pictures on top, which is what counts them. */
uint32_t FM_StockDisplay_imagesComposed(void);

/* The size of the display stock composes next, in the logical units
 * picture places are given in. A camera with more than one display (a rear
 * screen and a viewfinder) answers for the one stock has chosen, and the
 * answer changes when stock changes over; the displays' canvases may
 * differ in size and in shape. A picture is placed for the canvas of the
 * moment it is created and does not follow a change. */
void FM_StockDisplay_imageCanvas(uint16_t *width, uint16_t *height);

/* The same display's frame in pixels: what a caller that draws on the
 * output itself, not through pictures, has to fill. The canvas's size
 * where stock does not tell the frame. */
void FM_StockDisplay_imageFrame(uint16_t *width, uint16_t *height);

/* Which display stock composes next: a number that differs between the
 * camera's displays and means nothing else. It changes when stock chooses
 * another display, before the first composition for it, and stock may
 * compose for the new display before the caller runs again. The pictures
 * created before are then still stock's and still placed for the display
 * they were created on: destroy them and create them again for the canvas
 * FM_StockDisplay_imageCanvas then gives. Until then a picture created
 * with on_top is not drawn on the other display; any other picture is
 * drawn there at the place it was given, which is the wrong one. */
uint32_t FM_StockDisplay_imageOutput(void);

/* Several pictures changed as one. Stock composes its display when its
 * task asks for it after a display update, and the composing then runs
 * beside that task; pictures created and destroyed while one is under way
 * could be composed half changed. This waits for the composing under way to
 * finish, as stock itself does before it asks for the next: pictures changed
 * after it and before the caller returns to stock reach the screen
 * together. Returns 1, or 0 when stock was still composing after a bounded
 * wait: change nothing then and try at the next display update. Only on
 * stock's display task, where it may sleep. */
int FM_StockDisplay_imagesSettle(void);

#endif
