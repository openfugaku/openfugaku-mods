#ifndef FOCAL_SHIFT_MAP_H
#define FOCAL_SHIFT_MAP_H

#include <stdint.h>

/* WB SHIFT as a fly-out, the camera's map at its own size: 19 by 19 colored
 * dots (green to the left, red to the right, blue at the top, yellow at the
 * bottom, white in the middle), white center axes and a hollow square at
 * red and blue, each -9 to +9, with "R +2  B -1" under it. The arrows move
 * the point a step and a tap puts it under the finger; the dial does
 * nothing. OK keeps the shift; BACK dismisses, and the app puts back what
 * it opened with. Placed as Focal_FlyOutPicker places its panel. */
struct Focal_ShiftMapDelegate {
    /* Put the point at red and blue. */
    void (*set)(void *context, int red, int blue);
    /* Move the point from where the app holds it now, on the map: several
     * keys can come before the next layout. */
    void (*step)(void *context, int red, int blue);
    void (*keep)(void *context);
    void (*dismiss)(void *context);
    void (*dismissed)(void *context);
};

struct Focal_ShiftMapProps {
    uint32_t id;
    int red, blue;
    uint32_t anchor; /* the layer whose top the panel's top meets */
    float left;
    unsigned char presented;
    const struct Focal_ShiftMapDelegate *delegate;
    void *context;
};

void Focal_ShiftMap(struct Focal_ShiftMapProps props);
#define FOCAL_SHIFT_MAP(...) Focal_ShiftMap((struct Focal_ShiftMapProps){__VA_ARGS__})

#endif
