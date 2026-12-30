#ifndef FOCAL_FLUID_INDICATOR_H
#define FOCAL_FLUID_INDICATOR_H

#include "clay.h"
#include "Motion.h"

/* Indicator, from Fluid Kit's `indicator/index.ts` (MIT, Copyright (c) 2026
 * Mikhail Mogilnikov). A single thumb moves onto the active or selected item
 * on springs that preserve velocity when retargeted; the items do not move.
 *
 * Give each item a stable value and label. The thumb animates as the active
 * item changes. Supply `on_select` to handle a choice.
 *
 *   static const struct Focal_FluidIndicatorItem tabs[] = {
 *       {"photos", "Photos"}, {"albums", "Albums"},
 *   };
 *   FOCAL_FLUID_INDICATOR("tabs", .items = tabs, .count = 2,
 *       .default_selected = 0);
 *
 * To own selection yourself, set `controlled`, pass `selected` and `active`
 * on each layout pass. `items` and its strings must remain valid while the
 * indicator is active. Update caller-owned selection from `on_select` and
 * `on_active`. */

enum Focal_FluidIndicatorTrigger {
    FOCAL_FLUID_INDICATOR_AUTO,   /* hover from a pointer, press from touch */
    FOCAL_FLUID_INDICATOR_HOVER,  /* the item under a pointer */
    FOCAL_FLUID_INDICATOR_PRESS,  /* the item under a pressing finger */
    FOCAL_FLUID_INDICATOR_MANUAL, /* only `to` moves it */
};

/* The indicator's position, size, and presence springs. Durations are in
 * seconds; see `Focal_FluidSpring`. Defaults are 0.10, 0.11, and 0.12 seconds
 * for position, size, and presence, with no bounce. */
struct Focal_FluidIndicatorSprings {
    struct Focal_FluidSpring x, y, width, height, presence;
};
struct Focal_FluidIndicatorSprings Focal_FluidIndicatorSprings_defaults(void);

struct Focal_FluidIndicatorItem {
    const char *value, *label;
    unsigned char disabled;
    unsigned char separator_before; /* show a divider before this item */
    unsigned short width;           /* horizontal cell width, 0 fits the label */
};

#define FOCAL_FLUID_INDICATOR_MAX_ITEMS 16u

/* An item's box in its container's coordinates, as the indicator sees it. */
struct Focal_FluidIndicatorFrame {
    float x, y, width, height;
};

struct Focal_FluidIndicatorProps {
    const struct Focal_FluidIndicatorItem *items;
    unsigned int count;
    /* `selected` is the item it rests on, `default_selected` the one it
     * starts there. With `controlled` the caller owns the choice: the
     * component follows `selected` on every pass and `on_select` reports what
     * was chosen. Without it `selected` is only where it starts, and a tap
     * or a press let go on an item chooses the component's own. */
    unsigned int selected, default_selected;
    /* `active`: the item pointed at or chosen, or `FOCAL_FLUID_INDICATOR_REST`
     * for none. With `controlled`, the caller's `active` wins and
     * `on_active` reports the moves; without it the indicator keeps its own. */
    unsigned int active;
    unsigned char controlled;
    unsigned short width;       /* 0: fit the items */
    unsigned short height;      /* track height, or one row's height when vertical */
    unsigned short item_padding;
    unsigned short radius;      /* the container's corners */
    unsigned short item_radius; /* each item's corners, and the thumb's */
    unsigned short text_size;
    Clay_Color track, thumb, text, selected_text;
    Clay_Color pressed_thumb;  /* zero alpha keeps the usual thumb color */
    unsigned int trigger;
    /* A press released over a different item selects that item. Set
     * `no_click` to disable this behavior. */
    unsigned char no_click;
    /* Arrow keys move the thumb between items. Enabled unless trigger is
     * manual; set `no_focus` to disable keyboard navigation. */
    unsigned char no_focus;
    /* Use Text's glyph transitions for changing labels. A resting thumb
     * follows the fitted width as it changes. */
    unsigned char animate_labels;
    unsigned char vertical;    /* a menu column instead of a row of tabs */
    unsigned char contiguous_items; /* omit the default gap between items */
    /* Optional content in the cell's label layer. For fitted horizontal
     * tracks give custom content an item width, or omit this to draw the
     * measured label. */
    void (*draw_item)(void *context, unsigned int index, Clay_Color color);
    void (*on_select)(void *context, unsigned int index);
    void (*on_active)(void *context, int index); /* -1: the rest */
    void *context;
};

/* `active` for no item. */
#define FOCAL_FLUID_INDICATOR_REST ((unsigned int)-1)

/* State of one indicator, stored with its root layer. */
struct Focal_FluidIndicatorState {
    struct Focal_FluidIndicatorProps props;
    unsigned int selected, active, count;
    uint32_t root_id;            /* the container's layer id */
    uint32_t thumb_id;           /* the thumb layer's id */
    uint32_t cell_id[FOCAL_FLUID_INDICATOR_MAX_ITEMS];
    unsigned int down;           /* the item a press went down on */
    unsigned char pressing;      /* a press is following the finger */
    int focus_shown;             /* the item focus is on, or -1 */
    int hovered;                 /* hover item, -1 for no item */
    unsigned char pointer_over;  /* a hover target takes precedence over rest */
    uint32_t group_id;           /* the focus group over the cells */
    unsigned char group_ready;
    unsigned char focus_taken;   /* it entered its group on an unfocused screen */
    struct Focal_FluidMotion motion; /* cx, cy, width, height, presence */
    struct Focal_FluidIndicatorFrame frames[FOCAL_FLUID_INDICATOR_MAX_ITEMS];
};

/* Place the indicator on item `index` at once. */
void Focal_FluidIndicator_to(struct Focal_FluidIndicatorState *state,
                             unsigned int index, int instant);
/* Return the component-owned state for `id`, or null before its first layout
 * pass. Do not retain the pointer beyond the component's lifetime. */
struct Focal_FluidIndicatorState *Focal_FluidIndicator_state(uint32_t id);

/* The indicator and its items. `on_select` fires on the item chosen. */
void Focal_FluidIndicator(struct Focal_FluidIndicatorProps props);
#define FOCAL_FLUID_INDICATOR(name, ...) \
    FOCAL_KEYED(name) Focal_FluidIndicator((struct Focal_FluidIndicatorProps){__VA_ARGS__})

#endif
