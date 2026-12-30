#ifndef FOCAL_POPUP_TITLE_BAR_H
#define FOCAL_POPUP_TITLE_BAR_H

#include "focal_list_page.h"
#include "TitleBar.h"

struct Focal_Theme;

/* A popup window's own title, above its scrolling options. */
struct Focal_PopupTitleBarProps {
    const struct Focal_Row *title;
    const struct Focal_TitleArtwork *artwork;
    enum Focal_TitleAppearance appearance;
};

void Focal_PopupTitleBar(struct Focal_PopupTitleBarProps props);
/* During layout: prepare a title this bar will show, its icon and label, so
 * it lays out at its final metrics the first time it shows. */
void Focal_PopupTitleBar_prefetch(const struct Focal_Row *title,
                                  enum Focal_TitleAppearance appearance);
#define FOCAL_POPUP_TITLE_BAR(...) Focal_PopupTitleBar((struct Focal_PopupTitleBarProps){__VA_ARGS__})

#endif
