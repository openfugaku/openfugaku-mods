/* The C-test runner supplies the selected target's generator include path. */
#include "component_assets.c"
#include "x70_vectors.h"
#include "assets.h"
#include "focal_components.h"

/* Host checks that draw title artwork without the vector renderer measure a
 * square fallback; a check with its own measurement overrides this. */
__attribute__((weak)) int x70_vectors_measure(unsigned int id,
                                              unsigned int height,
                                              unsigned int *width)
{
    (void)id;
    if (!width || !height) return -1;
    *width = height;
    return 0;
}

__attribute__((weak)) int x70_vectors_ink_bounds(unsigned int id,
                                                  unsigned int height,
                                                  unsigned int canvas_width,
                                                  unsigned int canvas_height,
                                                  unsigned int *left,
                                                  unsigned int *top,
                                                  unsigned int *right,
                                                  unsigned int *bottom)
{
    (void)id;
    (void)height;
    (void)canvas_width;
    (void)canvas_height;
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    return -1;
}

/* Checks without the recipe editor's MENU STYLE settings draw the X100VI
 * theme's material. */
__attribute__((weak)) struct Focal_MaterialOptions Focalized_recipeEditorMaterial(void)
{
    return Focal_Theme_x100vi.material;
}
