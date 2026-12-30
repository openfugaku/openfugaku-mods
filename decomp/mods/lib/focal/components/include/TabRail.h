#ifndef FOCAL_TAB_RAIL_H
#define FOCAL_TAB_RAIL_H

#include "focal_list_page.h"
#include "clay.h"

struct Focal_Theme;

struct Focal_TabRailDelegate {
    void (*focused)(void *context, unsigned int tab);
    int (*leave)(void *context, uint8_t direction);
    void (*selected)(void *context, unsigned int tab);
};

struct Focal_TabRailProps {
    uint32_t id;
    enum Focal_AssetRole tabs[FOCAL_TABS];
    unsigned char tab_count, tab;
    enum Focal_FocusScope focus_scope;
    const struct Focal_TabRailDelegate *delegate;
    void *context;
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    unsigned char my_menu_tab; /* one-based index, or zero when absent */
    unsigned short my_menu_glyph;
    /* A tab the body dims and skips (stock's MY MENU while it is empty):
     * drawn in disabled ink, and no member of the rail's focus. */
    unsigned char tab_dimmed[FOCAL_TABS];
    /* A picture of the body's font drawn for a tab in place of its icon
     * (stock's own tab mark, a filled cell with the mark cut out), or 0:
     * the icon. */
    unsigned short tab_glyph[FOCAL_TABS];
    /* The chosen tab's screens, as a stock rail marks them on its box (the
     * X-E5's): with page_marks nonzero and more than one screen, a column
     * of marks at the box's right, the screen shown a large mark in the
     * accent and every other a small one in the box's ink. 0: no marks. */
    unsigned char page_marks, page, pages;
#endif
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* The X-T20's stock rail: one entry per stock tab, in the camera's own
     * look, with the pages of the chosen tab behind one entry. `entry` is
     * the slot of each page tab; the delegate reports slots. */
    unsigned char rail_count;
    unsigned char rail_page, rail_pages;
    unsigned char rail_neutral_separator;
    unsigned int rail_glyph[FOCAL_TABS];
    unsigned int rail_icon[FOCAL_TABS];     /* a vector drawn in place of the glyph, or 0 */
    unsigned char rail_entry[FOCAL_TABS];
    unsigned char rail_accent[FOCAL_TABS];
    unsigned char rail_divider[FOCAL_TABS];
    unsigned char rail_dimmed[FOCAL_TABS];
    unsigned short rail_accessory_glyph[FOCAL_TABS];
    unsigned char rail_left_cue[FOCAL_TABS];
#endif
};
void Focal_TabRail(struct Focal_TabRailProps props);
#define FOCAL_TAB_RAIL(...) Focal_TabRail((struct Focal_TabRailProps){__VA_ARGS__})
/* Draw the page marks as the next child of a vertically laid-out tab. */
void Focal_TabRail_pageBoxes(unsigned int width, unsigned int height,
                            unsigned int page, unsigned int pages, Clay_Color ink);
uint32_t Focal_TabRail_member(uint32_t rail, unsigned int index);

#endif
