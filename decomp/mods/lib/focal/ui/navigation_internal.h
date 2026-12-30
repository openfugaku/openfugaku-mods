#ifndef FOCAL_NAVIGATION_INTERNAL_H
#define FOCAL_NAVIGATION_INTERNAL_H

#include "include/focal_navigation.h"

struct Focal_NavigationRecord;

/* A page kept underneath: its retained subtree, the depth it was the top of
 * and the focus it had. */
struct Focal_NavigationPage {
    struct Focal_Retained retained;
    uint32_t depth;
    uint32_t focus_layer_id, focus_element;
};

struct Focal_NavigationState {
    struct Focal_NavigationState *next;
    struct Focal_RetainedLayer *saved;
    unsigned int saved_capacity;
    struct Focal_NavigationStyle style;
    struct Focal_NavigationProps props;
    uint32_t id;
    uint32_t depth, page_key;
    uint8_t phase;
    uint8_t replacing, retire_replaced;
    struct Focal_NavigationRecord *record;
    struct Focal_Transition transition;
    struct Focal_PushLayers bound; /* the layers its flight drives */
    struct Focal_NavigationPage pages[FOCAL_NAVIGATION_RETAINED];
    struct Focal_Retained leaving;
};

#endif
