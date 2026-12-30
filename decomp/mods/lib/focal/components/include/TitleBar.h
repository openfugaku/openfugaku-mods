#ifndef FOCAL_TITLE_BAR_H
#define FOCAL_TITLE_BAR_H

#include "focal_list_page.h"

struct Focal_Theme;

enum Focal_TitleAppearance {
    FOCAL_TITLE_APPEARANCE_DEFAULT,
    FOCAL_TITLE_APPEARANCE_LIVE,
    FOCAL_TITLE_APPEARANCE_CONFIRMATION,
    FOCAL_TITLE_APPEARANCE_FULL_PAGE,
    FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE,
    FOCAL_TITLE_APPEARANCE_GROUPED_MENU,
    FOCAL_TITLE_APPEARANCE_MATERIAL_FULL_PAGE,
    /* A full page's band insets, drawn where it is laid out rather than over
     * the content: its shadow falls behind the rows below it, as the body's
     * own screen leaves the focused row's face flat. */
    FOCAL_TITLE_APPEARANCE_PAGE_BAND,
    FOCAL_TITLE_APPEARANCE_LIVE_SLIDER,
};

/* What the root title bar draws. */
struct Focal_TitleBarProps {
    struct Focal_Text title;
    unsigned int badge_glyph;
    unsigned char page, pages;
    unsigned char accent;
    unsigned char separate_text_paint;
    /* The selected custom setting, drawn before the page counter in the
     * custom-setting color: its favorite slot, 1 to 7, as a badge (C1), or
     * with slot 0 the icon glyph of a file in no slot. Both zero draw none. */
    unsigned char custom_slot;
    unsigned int custom_glyph;
    enum Focal_TitleAppearance appearance;
    /* 1 condenses a left-aligned title that would reach the page counter
     * into the space before it, and clips it there; 0 draws it at its width. */
    unsigned char fit_title;
};

void Focal_TitleBar(struct Focal_TitleBarProps props);
#define FOCAL_TITLE_BAR(...) Focal_TitleBar((struct Focal_TitleBarProps){__VA_ARGS__})

#endif
