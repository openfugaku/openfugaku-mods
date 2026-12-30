#ifndef FOCAL_FLUID_MORPH_H
#define FOCAL_FLUID_MORPH_H

#include "clay.h"
#include "Glass.h"
#include "MorphMotion.h"

/* Morph from Fluid Kit (MIT, Copyright (c) 2026 Mikhail Mogilnikov).
 * State and match boxes are relative to the footprint and the state,
 * respectively. A zero width or height fits the state content along that
 * axis. Content must participate in normal flow along an axis it sizes.
 * Supply one match box per state. A zero-size match box omits that match.
 * State and match arrays are borrowed for the current layout pass. */
struct Focal_FluidMorphState {
    struct Focal_FluidMorphBox box;
    float radius;
    Clay_Color fill;                /* Optional solid coat over glass. */
    int next;                      /* Target on tap or Activate. Use -1 to disable. */
    unsigned char glass, dark;
    unsigned char has_corners;     /* Use the four radii instead of radius. */
    unsigned char has_corner_shape;
    struct Focal_FluidRadii corners;
    float corner_shape;            /* CSS superellipse exponent. Default 1 (round). */
    struct Focal_FluidGlassVariants variants; /* Used by a state with glass enabled. */
};

struct Focal_FluidMorphMatch {
    /* One box per state. NULL measures a layer registered in draw_state. */
    const struct Focal_FluidMorphBox *boxes;
};

/* At most this many match indices can refer to measured layers. Explicit
 * boxes can use later indices. */
#define FOCAL_FLUID_MORPH_MEASURED_MATCHES 8u
struct Focal_FluidMorphSlots;

/* Register a layer that keeps the match's space in the state layout. Use a
 * dedicated layer for the shared content. Morph owns that layer's opacity
 * during a flight. The slots pointer is only valid during draw_state. */
void Focal_FluidMorph_markMatch(struct Focal_FluidMorphSlots *slots,
                               unsigned int match, Clay_ElementId layer);

struct Focal_FluidMorphProps {
    unsigned short width, height;   /* Footprint in the parent layout. */
    int state, back_state;         /* Use -1 for back_state to leave Back to the parent. */
    const struct Focal_FluidMorphState *states;
    unsigned int state_count;
    const struct Focal_FluidMorphMatch *matches;
    unsigned int match_count;
    const struct Focal_FluidSpringSet *grow, *shrink; /* Optional per-channel overrides. */
    unsigned char immediate;
    /* Optional event time of the state request, in the Focal clock. Zero uses
     * the current layout time. The first frame catches up from this instant. */
    double requested_at_ms;
    /* Declare content. Morph also lays out a fitting destination before
     * it appears, so use the lifecycle callbacks for side effects. */
    void (*draw_state)(void *context, int state, struct Focal_FluidMorphSlots *slots);
    /* Called inside each matched part's current box, which grows and fades
     * with the transition. The match index identifies the same part in every state. */
    void (*draw_match)(void *context, unsigned int match, int state);
    void (*on_request)(void *context, int state);
    void (*on_start)(void *context, int to, int from);
    void (*on_progress)(void *context, float progress, int to, int from);
    void (*on_rest)(void *context, int state);
    void *context;
};

void Focal_FluidMorph(struct Focal_FluidMorphProps props);
#define FOCAL_FLUID_MORPH(name, ...) \
    FOCAL_KEYED(name) Focal_FluidMorph((struct Focal_FluidMorphProps){__VA_ARGS__})

#endif
