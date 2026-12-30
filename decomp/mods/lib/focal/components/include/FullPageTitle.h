#ifndef FOCAL_FULL_PAGE_TITLE_H
#define FOCAL_FULL_PAGE_TITLE_H

#include "focal_list_page.h"
#include "TitleBar.h"

struct Focal_Theme;

struct Focal_FullPageTitleProps {
    const struct Focal_Row *title;
    enum Focal_TitleAppearance appearance;
};

void Focal_FullPageTitle(struct Focal_FullPageTitleProps props);
#define FOCAL_FULL_PAGE_TITLE(...) Focal_FullPageTitle((struct Focal_FullPageTitleProps){__VA_ARGS__})

#endif
