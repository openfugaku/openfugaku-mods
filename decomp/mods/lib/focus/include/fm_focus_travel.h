#ifndef FM_FOCUS_TRAVEL_H
#define FM_FOCUS_TRAVEL_H
#include <stdbool.h>

/* How far autofocus may move the lens, and where the lens goes when a press
 * finds no focus. Still photos only: movies, pre-AF and the one-press AF of
 * manual focus stay stock. */

enum FM_FocusMissPlace {
    FM_FOCUS_MISS_STOCK,        /* where stock's contrast search leaves it */
    FM_FOCUS_MISS_BACK,         /* where it was before the press */
    FM_FOCUS_MISS_DISTANCE      /* at a distance */
};

/* What a feature may set; each member is optional. They run on the camera's
 * autofocus tasks, limits several times in one press, so they neither wait nor
 * save. A press may use phase detection, the contrast search, or first one and
 * then the other. */
struct FM_FocusTravel {
    /* The nearest and the farthest distance in millimeters. Both are 0 on entry,
     * which means the lens's own end. A limit nearer than the lens focuses has no
     * effect. */
    void (*limits)(unsigned int *nearest, unsigned int *farthest);
    /* A limit shortened a contrast search or stopped a move, once in a press. */
    void (*held)(void);
    /* The contrast search of a press in single AF ended. */
    void (*ended)(bool focused);
    /* The same search found no focus: where the lens goes. *distance is in
     * millimeters, 65535 for infinity. */
    enum FM_FocusMissPlace (*missed)(unsigned int *distance);
};

/* One feature at a time; 0 leaves the lens to stock. */
void FM_Focus_setTravel(const struct FM_FocusTravel *travel);

#endif
