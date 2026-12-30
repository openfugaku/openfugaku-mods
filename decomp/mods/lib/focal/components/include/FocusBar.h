#ifndef FOCAL_FOCUS_BAR_H
#define FOCAL_FOCUS_BAR_H

struct Focal_Theme;

/* A focus decoration sized by its parent list or container. */
struct Focal_FocusBarProps {
    unsigned char focused, stripe, accent, rail_focused;
};

void Focal_FocusBar(struct Focal_FocusBarProps props);
#define FOCAL_FOCUS_BAR(...) Focal_FocusBar((struct Focal_FocusBarProps){__VA_ARGS__})

#endif
