#ifndef FOCAL_VECTOR_ICON_H
#define FOCAL_VECTOR_ICON_H

#include "clay.h"

struct Focal_VectorShadow;

struct Focal_VectorIconProps {
    unsigned int id, width, height;
    /* The artwork's paint set; 0 takes the artwork's own stock place. */
    unsigned int paint_set;
    Clay_Color color;
    const struct Focal_VectorShadow *shadow;
    unsigned int shadow_source, outline;
    Clay_Color outline_color;
    int z_index;
};

void Focal_VectorIcon(struct Focal_VectorIconProps props);
#define FOCAL_VECTOR_ICON(...) Focal_VectorIcon((struct Focal_VectorIconProps){__VA_ARGS__})

#endif
