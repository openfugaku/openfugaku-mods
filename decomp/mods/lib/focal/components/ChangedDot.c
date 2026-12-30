#include "ChangedDot.h"
#include "components_internal.h"
#include "focal_components.h"

void Focal_ChangedDot(struct Focal_ChangedDotProps props)
{
    if (!props.size) return;
    const Clay_Color accent = Focal_Material_surface(
        Focal_theme()->material, FOCAL_SURFACE_ACCENT).fill;
    CLAY(FOCAL_ID("changed dot"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(props.size),
                              CLAY_SIZING_FIXED(props.size)}},
        .backgroundColor = accent,
        .cornerRadius = CLAY_CORNER_RADIUS((float)props.size / 2.0f),
    }) {}
}
