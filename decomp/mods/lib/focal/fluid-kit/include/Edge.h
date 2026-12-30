#ifndef FOCAL_FLUID_EDGE_H
#define FOCAL_FLUID_EDGE_H

/* Scroll Edge from Fluid Kit's blur/liquid-blur.css (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). Follows the scroll view's content offset. */
#include "focal_scroll_view.h"
#include "focal_effects_filters.h"

struct Focal_ScrollEdge {
    float start, end, strength;
};
#define FOCAL_FLUID_EDGE_DEFAULT {.start = 28, .end = 28, .strength = 1}

static inline float Focal__FluidEdge_cap(float limit, float hidden)
{
    return limit > 0 && hidden > 0 ? (hidden < limit ? hidden : limit) : 0;
}

static inline void Focal_FluidEdge_didScroll(struct Focal_LayerTree *tree,
    const struct Focal_ScrollView *view, const void *context)
{
    const struct Focal_ScrollEdge *edge = context;
    const float overflow = view->content_length - view->viewport_length;
    struct Focal_EffectsEdgeFade fade = {0};
    if (edge && edge->strength > 0 && overflow > 0) {
        const float offset = view->physics.offset;
        const float start = Focal__FluidEdge_cap(view->viewport_length,
            Focal__FluidEdge_cap(edge->start, offset));
        fade = (struct Focal_EffectsEdgeFade){
            .start = start,
            .end = Focal__FluidEdge_cap(view->viewport_length - start,
                Focal__FluidEdge_cap(edge->end, overflow - offset)),
            .extent = view->viewport_length,
            .strength = edge->strength < 1 ? edge->strength : 1,
            .horizontal = view->style.horizontal,
        };
    }
    Focal_Effects_edgeFade(tree, view->content_id,
        fade.start > 0 || fade.end > 0 ? &fade : 0);
}
#endif
