#ifndef FM_OSD_CAPTURE_H
#define FM_OSD_CAPTURE_H

/* Stock's shooting display as items to draw. The processor's adapter
 * (osd-capture/<soc>) translates stock's own items at the end of each stock
 * display update; a client draws them on its own task. Two slots carry the
 * frames between the two tasks: the client reads one, and stock writes the
 * other, where the newest frame waits, so neither side waits. */

enum FM_OSDItemType {
    /* Stock vector artwork `source`, its black, white and red placeholders
     * painted with colors[0..2]. */
    FM_OSD_ARTWORK = 1,
    /* A filled box: colors[0] over colors[1]. */
    FM_OSD_SOLID = 2,
    /* ARGB8888 pixels at the frame's pixels + `source`: source_width by
     * source_height, `pitch` pixels per row, drawn at the item's size. Stock
     * redraws its own surface in place, so the frame keeps a copy. */
    FM_OSD_IMAGE = 3,
    /* A line of stock's text: the frame's texts[source], in colors[0],
     * filling the item's box. source_width by source_height is the font's
     * cell in the output's pixels. */
    FM_OSD_TEXT = 4,
};

struct FM_OSDColor {
    unsigned char r, g, b, a;
};

struct FM_OSDItem {
    short x, y;
    unsigned short width, height;
    /* Screen-space clip; the item's own box when stock has none. */
    short clip_left, clip_top, clip_right, clip_bottom;
    unsigned char type;
    /* The adapter's own label for the item, for checks (EXR II: stock's
     * object kind). Drawing never reads it. */
    unsigned char tag;
    unsigned short pitch;
    unsigned int source;
    unsigned short source_width, source_height;
    struct FM_OSDColor colors[3];
};

#define FM_OSD_CAPTURE_CROSSES 16u
#define FM_OSD_CAPTURE_TEXTS 4u
/* UTF-8 with its terminator. */
#define FM_OSD_CAPTURE_TEXT_BYTES 64u

/* A cross: a horizontal and a vertical stroke through the box center, the
 * box's full width and height. */
struct FM_OSDCaptureCross {
    short left, top, right, bottom;
    unsigned short stroke;
    unsigned char red, green, blue, alpha;
};

struct FM_OSDCaptureFrame {
    unsigned int generation;
    unsigned int count;
    /* Stock shows something the adapter cannot translate: stock draws. */
    unsigned int fallback;
    /* The output the items are placed on, in pixels. */
    unsigned int width, height;
    unsigned int cross_count;
    struct FM_OSDCaptureCross crosses[FM_OSD_CAPTURE_CROSSES];
    unsigned int text_count;
    char texts[FM_OSD_CAPTURE_TEXTS][FM_OSD_CAPTURE_TEXT_BYTES];
    /* The images' pixels, as stock had them when the frame was taken. */
    unsigned int *pixels;
    unsigned int pixel_words;
    struct FM_OSDItem items[];
};

struct FM_OSDCaptureClient {
    /* The client draws `frame` in full and its display covers stock's now,
     * so stock's redraw of it is unseen. */
    int (*covers_stock)(const struct FM_OSDCaptureFrame *frame);
    /* A newer frame is waiting; called on stock's task, outside its locks. */
    void (*changed)(void);
};

/* Client task. claim starts the capture (1 when held); release stops it and
 * frees the slots once stock's task has left them. */
int FM_OSDCapture_claim(const struct FM_OSDCaptureClient *client);
void FM_OSDCapture_release(void);
/* Client task, once per frame step: make the newest frame the one read and
 * return it. It stays valid and unchanged until the next acquire or
 * release. */
const struct FM_OSDCaptureFrame *FM_OSDCapture_acquire(void);
/* The frame the last acquire returned, or 0. */
const struct FM_OSDCaptureFrame *FM_OSDCapture_frame(void);
/* Client task, each frame step: once the client stops covering stock's
 * display, stock redraws what it skipped. */
void FM_OSDCapture_settleStock(void);
/* Any task: 1 when stock's latest render request was skipped because the
 * client covered stock's display. A stock frame presented then bypassed the
 * skip; one presented after an uncovered request was already on its way. */
int FM_OSDCapture_stockRenderSkipped(void);

/* Adapter side, on stock's task. begin returns the client while the capture
 * is held, keeping release out until end. frame returns the write slot with
 * room for `count` items and no pixels, or 0 when it cannot grow. pixels
 * gives that frame room for `words` image pixels, or returns 0. publish makes
 * it the newest frame when its content changed and returns whether it did. */
extern const struct FM_OSDCaptureClient *volatile FM_osdCaptureClient;
const struct FM_OSDCaptureClient *FM_OSDCapture_begin(void);
struct FM_OSDCaptureFrame *FM_OSDCapture_writeFrame(unsigned int count);
unsigned int *FM_OSDCapture_writePixels(unsigned int words);
int FM_OSDCapture_publish(void);
/* The last published frame, for the adapter. */
const struct FM_OSDCaptureFrame *FM_OSDCapture_newest(void);
void FM_OSDCapture_end(void);

#endif
