#ifndef FOCAL_SCROLL_ARROW_H
#define FOCAL_SCROLL_ARROW_H

#include "clay.h"

struct Focal_Theme;

struct Focal_ScrollArrowDelegate {
    void (*selected)(void *context, int down);
};

struct Focal_ScrollArrowProps {
    int down, visible;
    const struct Focal_ScrollArrowDelegate *delegate;
    void *context;
};

void Focal_ScrollArrow(struct Focal_ScrollArrowProps props);
#define FOCAL_SCROLL_ARROW(...) Focal_ScrollArrow((struct Focal_ScrollArrowProps){__VA_ARGS__})

#endif
