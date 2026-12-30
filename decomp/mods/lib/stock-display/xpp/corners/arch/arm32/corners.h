/* X-Processor Pro and 4 draw-object fields and pure matching for the corner items.
 * Units are OSD pixels of the selected output. */
#ifndef FM_STOCK_DISPLAY_XPP_CORNERS_H
#define FM_STOCK_DISPLAY_XPP_CORNERS_H

#include <target/fm_stock_display_corner_places.h>

/* The stock 0x54-byte draw object (display notes 1.1): resource +0x04, type +0x0c, origin +0x10/+0x12,
 * offset +0x14/+0x16 (the status block's origin argument), art size +0x18/+0x1a, clip +0x22..+0x28. */
enum {
    OBJECT_BYTES = 0x54, OBJECT_RESOURCE = 0x04, OBJECT_X = 0x10, OBJECT_Y = 0x12,
    OBJECT_OFFSET_X = 0x14, OBJECT_OFFSET_Y = 0x16, OBJECT_W = 0x18, OBJECT_H = 0x1a,
    OBJECT_CLIP_X = 0x22, OBJECT_CLIP_Y = 0x24, OBJECT_CLIP_W = 0x26,
};

/* One move: the stock object drawn on `screen` with a resource in [first, last] at drawn position
 * (x, y) (origin + offset) and art size w x h goes to (to_x, to_y). */
struct corner_move {
    unsigned short screen, w, h;
    short x, y, to_x, to_y;
    unsigned int first, last;
};

/* The body's places. */
#define CORNER_MOVE(screen, w, h, x, y, to_x, to_y, first, last) {screen, w, h, x, y, to_x, to_y, first, last},
static const struct corner_move corner_moves[] = { XPP_STOCK_DISPLAY_CORNERS(CORNER_MOVE) };
#undef CORNER_MOVE
enum { CORNER_MOVES = sizeof corner_moves / sizeof corner_moves[0] };

/* The move for a stock object, or 0. Reads the object's halfwords in place (no copy). */
static inline const struct corner_move *corner_match(unsigned int screen, const void *object)
{
    const unsigned char *o = (const unsigned char *)object;
    const short *h = (const short *)object;
    const unsigned int resource = *(const unsigned int *)(o + OBJECT_RESOURCE);
    const struct corner_move *move;
    int x, y;
    for (move = corner_moves; move < corner_moves + CORNER_MOVES; ++move) {
        if (move->screen != screen) continue;
        x = h[OBJECT_X / 2] + h[OBJECT_OFFSET_X / 2];
        y = h[OBJECT_Y / 2] + h[OBJECT_OFFSET_Y / 2];
        if (x == move->x && y == move->y && (unsigned short)h[OBJECT_W / 2] == move->w &&
            (unsigned short)h[OBJECT_H / 2] == move->h && resource >= move->first && resource <= move->last)
            return move;
    }
    return 0;
}

#endif
