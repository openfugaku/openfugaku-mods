#ifndef XPP_FOCAL_SECTIONS_H
#define XPP_FOCAL_SECTIONS_H

/* A stock section can contain four levels of lib/menu pages. */
#define XPP_FOCAL_LEVEL_MAX 5u
/* A section page Focal owns (menu_model.c): the level the page shows and
 * the tab row it was opened from. */
struct FM_XppFocalSectionLevel {
    unsigned int tab, key, row, top, raw_rows, raw_row, rows, page_size;
    /* The tab row and scroll position a section was opened from. */
    unsigned int tab_row, tab_top;
};

/* What tests read about the open scale on the shared slider (menu_model.c
 * follows the page there): its size, the step it shows, how often it opened
 * and how many of its steps were applied. */
struct FM_XppFocalAxisProbe {
    unsigned int active, count, index, opens, applies;
};
extern volatile struct FM_XppFocalAxisProbe FM_XppFocal_axisProbe;

struct FM_XppFocalStockTarget {
    const void *table;
    unsigned int raw, key, child;
};

int FM_XppFocal_menuStockTarget(unsigned int tab, unsigned int visible,
                                   struct FM_XppFocalStockTarget *out);

#endif
