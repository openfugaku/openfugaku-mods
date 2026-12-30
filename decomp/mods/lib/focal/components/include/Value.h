#ifndef FOCAL_VALUE_H
#define FOCAL_VALUE_H

#include "clay.h"
#include "focal_list_page.h"

struct Focal_Theme;

struct Focal_ValueProps {
    const struct Focal_Row *row;
    unsigned int index;
    Clay_Color disclosure;
    unsigned char force_disclosure;
    /* Text color; alpha 0 uses the theme's (dimmed when the row is disabled). */
    Clay_Color ink;
};

void Focal_Value(struct Focal_ValueProps props);
#define FOCAL_VALUE(...) Focal_Value((struct Focal_ValueProps){__VA_ARGS__})

#endif
