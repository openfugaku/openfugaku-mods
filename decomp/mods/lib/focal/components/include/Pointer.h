#ifndef FOCAL_POINTER_H
#define FOCAL_POINTER_H

struct Focal_Theme;

/* The floating ‹ at the theme's pointer size, its strokes floating at `z`
 * (at least its declaring element's). Focal_Pointer_plan hands its icons to
 * `plan` (FM_FocalRenderer_planVector) for preparation ahead of first use. */
struct Focal_PointerProps {
    int z_index;
};

void Focal_Pointer(struct Focal_PointerProps props);
#define FOCAL_POINTER(...) Focal_Pointer((struct Focal_PointerProps){__VA_ARGS__})
void Focal_Pointer_plan(const struct Focal_Theme *theme,
                        void (*plan)(unsigned int id, unsigned int size));

#endif
