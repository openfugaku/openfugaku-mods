#ifndef FOCAL_FLUID_LIFT_H
#define FOCAL_FLUID_LIFT_H

#include "clay.h"
#include "Motion.h"

/* Lift, from Fluid Kit's lift/index.ts (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov). A long press raises caller-provided content into a menu.
 * Slide onto a choice while still holding, or tap after lifting. */
#define FOCAL_FLUID_LIFT_ACTIONS 12u
#define FOCAL_FLUID_LIFT_ROW_HEIGHT 44u
#define FOCAL_FLUID_LIFT_SCALE 1.04f
#define FOCAL_FLUID_LIFT_DELAY 500u
#define FOCAL_FLUID_LIFT_GAP 10.0f
#define FOCAL_FLUID_LIFT_RADIUS 16u
#define FOCAL_FLUID_LIFT_DIM 0.2f
#define FOCAL_FLUID_LIFT_BLUR 12.0f
#define FOCAL_FLUID_LIFT_MARGIN 12.0f

enum Focal_FluidLiftPlacement {
    FOCAL_FLUID_LIFT_AUTO, FOCAL_FLUID_LIFT_BELOW, FOCAL_FLUID_LIFT_ABOVE,
};

struct Focal_FluidLiftBox { float x, y, width, height; };

struct Focal_FluidLiftLayout {
    struct Focal_FluidLiftBox preview, menu;
    unsigned char menu_scrolls;
};

struct Focal_FluidSpring Focal_FluidLiftSpring(void);
struct Focal_FluidLiftLayout Focal_FluidLiftPlace(struct Focal_FluidLiftBox target,
    float preview_width, float preview_height, float menu_width, float menu_height,
    float screen_width, float screen_height, enum Focal_FluidLiftPlacement placement);

struct Focal_FluidLiftAction {
    const char *label;
    unsigned char disabled, destructive, separator_before;
};

struct Focal_FluidLiftProps {
    unsigned short width, height, menu_width, row_height, radius;
    /* An optional preview at its own size. With no preview, Lift draws the
     * target content again in the overlay, centered on its original box. */
    unsigned short preview_width, preview_height;
    void (*draw_target)(void *context);
    void (*draw_preview)(void *context);
    Clay_Color card, menu;
    Clay_Color dim; /* 0 alpha: default black scrim */
    float blur;     /* Backdrop radius in pixels. Zero uses the default. */
    unsigned char no_blur;
    const struct Focal_FluidLiftAction *actions;
    unsigned int count;
    unsigned char leading_actions; /* actions arranged side by side above the list */
    unsigned char glass_menu;
    unsigned char placement;      /* enum Focal_FluidLiftPlacement */
    unsigned short delay_ms;       /* zero: FOCAL_FLUID_LIFT_DELAY */
    float scale;                   /* zero: FOCAL_FLUID_LIFT_SCALE */
    struct Focal_FluidSpring spring; /* zero duration: Focal_FluidLiftSpring() */
    unsigned char opened, controlled, immediate;
    void (*on_open_change)(void *context, int opened);
    void (*on_open)(void *context);
    void (*on_close)(void *context);
    /* Return nonzero to dismiss after selection, or zero to keep the menu open. */
    int (*on_select)(void *context, unsigned int index);
    void (*on_highlight)(void *context, int index); /* -1: off the actions */
    /* Optional action content inside the focusable row. The label is used by default. */
    void (*draw_action)(void *context, unsigned int index, int highlighted);
    void *context;
};

void Focal_FluidLift(struct Focal_FluidLiftProps props);
#define FOCAL_FLUID_LIFT(name, ...) \
    FOCAL_KEYED(name) Focal_FluidLift((struct Focal_FluidLiftProps){__VA_ARGS__})

#endif
