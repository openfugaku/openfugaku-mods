#ifndef FOCAL_WINDOW_TITLE_BAR_H
#define FOCAL_WINDOW_TITLE_BAR_H

#include "focal_list_page.h"
#include "TitleBar.h"

struct Focal_Theme;

/* Floating title ink follows its owning layer in Clay's layout order. */
struct Focal_WindowTitleBarProps {
    const struct Focal_Row *title;
    int z_index;
    enum Focal_TitleAppearance appearance;
};

void Focal_WindowTitleBar(struct Focal_WindowTitleBarProps props);
#define FOCAL_WINDOW_TITLE_BAR(...) Focal_WindowTitleBar((struct Focal_WindowTitleBarProps){__VA_ARGS__})

#endif
