#ifndef FOCAL_LIST_SCREEN_H
#define FOCAL_LIST_SCREEN_H

#include "focal_list_page.h"
#include "ScrollArrow.h"

struct Focal_Theme;

/* The same frame with the window's rows laid out in this screen: the value
 * editor's list. */
struct Focal_ListScreenProps {
    const struct Focal_ListPage *page;
    unsigned char clip_label, arrows, focus_bar;
    /* The row carrying the focus bar (the window's first by default). */
    unsigned char focus_row;
    unsigned char separate_row_paint;
    const struct Focal_ScrollArrowDelegate *arrow_delegate;
    void *context;
};
void Focal_ListScreen(struct Focal_ListScreenProps props);
#define FOCAL_LIST_SCREEN(...) Focal_ListScreen((struct Focal_ListScreenProps){__VA_ARGS__})

#endif
