#ifndef FOCAL_FLY_OUT_PICKER_H
#define FOCAL_FLY_OUT_PICKER_H

#include <stdint.h>

/* A picker that comes out of the row it belongs to, as the camera menus'
 * option panel does: flush against the column at `left`, its top level with
 * the top of the `anchor` layer (raised only as far as it must be to stay on
 * screen), in the fly-out material. A list draws a check beside the current
 * choice and a rule between rows; a grid marks the current cell with a dot.
 * The callback declares an item's content inside its cell. */
struct Focal_FlyOutPickerDelegate {
    void (*draw)(void *context, unsigned int index, int focused, int current);
    void (*chosen)(void *context, unsigned int index);
    void (*dismiss)(void *context);
    void (*dismissed)(void *context);
    /* Optional: a list item that leads further (a white balance to its
     * WB SHIFT) ends in a chevron; RIGHT or a tap on the chevron calls `more`. */
    int (*has_more)(void *context, unsigned int index);
    void (*more)(void *context, unsigned int index);
};

struct Focal_FlyOutPickerProps {
    uint32_t id;                 /* the caller's name for this picker, or 0 */
    const char *title;           /* a question above the choices, or 0 */
    unsigned int count;
    unsigned int columns;        /* columns of a grid, or one for a list */
    unsigned int initial;        /* initial focus on each opening */
    int current;                 /* currently selected item, or -1 */
    uint32_t anchor;             /* the layer whose top the panel's top meets, or 0 */
    float left;                  /* the panel's left edge, moved left to fit the screen */
    float width;                 /* a list's widest row, padding and check included; a grid is
                                    as wide as its columns */
    unsigned char presented;
    const struct Focal_FlyOutPickerDelegate *delegate;
    void *context;
};

/* A list row's height, its label's size and the room beside the label
 * (padding, check and gap), for callers measuring labels. */
enum { FOCAL_FLY_OUT_ROW = 57, FOCAL_FLY_OUT_TEXT = 35, FOCAL_FLY_OUT_CHECK = 36,
       FOCAL_FLY_OUT_ROOM = 12 + 26 + 10 + 16,
       /* added to the width of a list whose items lead further */
       FOCAL_FLY_OUT_MORE = 34 };

void Focal_FlyOutPicker(struct Focal_FlyOutPickerProps props);
#define FOCAL_FLY_OUT_PICKER(...) \
    Focal_FlyOutPicker((struct Focal_FlyOutPickerProps){__VA_ARGS__})

#endif
