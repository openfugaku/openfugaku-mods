/* Fluid Kit's glass group, from `blur/group.ts` (MIT, Copyright (c) 2026
 * Mikhail Mogilnikov): one surface of glass shared by a root's children.
 *
 * The core resolves the group's material values and its edge allowance.
 * Blob.c builds the outline, BlobMesh.c tessellates it, and the Glass Group
 * component places and paints it. */
#include "Glass.h"

struct Focal_FluidGlassGroupStyle Focal_FluidGlassGroupStyle_defaults(void)
{
    struct Focal_FluidGlassGroupStyle style = {
        0.5f, 0.5f, FOCAL_FLUID_GROUP_MERGE, 0,
    };
    return style;
}

struct Focal_FluidGlassGroup Focal_FluidGlassGroup_init(
    struct Focal_FluidGlassGroupStyle style, int dark)
{
    struct Focal_FluidGlassGroup group;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    if (style.transparency > 0.0f) variants.transparency = style.transparency;
    if (style.depth > 0.0f) variants.depth = style.depth;
    if (style.merge > 0.0f) variants.merge = style.merge;
    variants.lens = style.lens;
    group.style = style;
    Focal_FluidGlassVariants_resolve(&variants, dark, &group.look);
    /* `MARGIN`: the edge and the shadow reach this far outside the children. */
    group.margin = FOCAL_FLUID_GROUP_MARGIN;
    return group;
}
