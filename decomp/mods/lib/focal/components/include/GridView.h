#ifndef FOCAL_GRID_VIEW_H
#define FOCAL_GRID_VIEW_H

#include <stdint.h>

#include "Grid.h"
#include "focal_lazy_list.h"

struct Focal_GridViewSource {
    int (*can_focus)(const void *context, uint32_t index);
    void (*tile)(void *context, unsigned int index, int focused);
};

struct Focal_GridViewDelegate {
    void (*focused)(void *context, unsigned int index);
    void (*selected)(void *context, unsigned int index);
    void (*cancelled)(void *context);
};

struct Focal_GridViewProps {
    uint32_t id;
    const struct Focal_Grid *grid;
    const struct Focal_GridViewSource *source;
    const struct Focal_GridViewDelegate *delegate;
    void *context;
    unsigned int count;
    struct Focal_FocusRequest focus;
};

void Focal_GridView(struct Focal_GridViewProps props);
#define FOCAL_GRID_VIEW(...) Focal_GridView((struct Focal_GridViewProps){__VA_ARGS__})

#endif
