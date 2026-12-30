#ifndef FOCAL_FLUID_GLASS_INTERNAL_H
#define FOCAL_FLUID_GLASS_INTERNAL_H

#include "Glass.h"
#include "focal_components.h"

#ifdef FOCAL_PREVIEW_COLOR_SCHEME
struct Focal_MaterialOptions Focal_Preview_material(struct Focal_MaterialOptions options);
#endif

static inline struct Focal_MaterialOptions Focal__FluidGlass_material(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_MaterialOptions options = theme ? theme->material : (struct Focal_MaterialOptions){0};
#ifdef FOCAL_PREVIEW_COLOR_SCHEME
    options = Focal_Preview_material(options);
#endif
    return options;
}

static inline int Focal__FluidGlass_isFlat(void)
{
    return Focal__FluidGlass_material().look == FOCAL_MATERIAL_FUJIMOD;
}

/* Current ancestor depth counts only Glass panes, so nested content keeps
 * its own material and the group receives its immediate panes. */
unsigned int Focal__FluidGlass_depth(void);
int Focal__FluidGlassGroup_acceptsPane(unsigned int depth);
/* The group whose panes are declared here, or 0. The group builds its outline
 * when it is placed: a component that moves panes without laying out places
 * it again (Focal_setNeedsPlace). */
uint32_t Focal__FluidGlassGroup_here(void);
uint32_t Focal__FluidGlassGroup_pane(uint32_t id, unsigned int depth, float radius,
                                    const struct Focal_FluidGlassLook *look);
void Focal__FluidGlass_filterLook(struct Focal_FluidGlassLook *look);
float Focal__FluidGlass_quality(void);

#endif
