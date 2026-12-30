#ifndef FOCAL_SHIFT_GRID_H
#define FOCAL_SHIFT_GRID_H

#include "focal_list_page.h"
#include "focal_footer.h"
#include "KeyActionRow.h"

/* A two-axis live adjustment. Its device map owns settings and stock art. */
struct Focal_ShiftGrid {
    unsigned int title_resource, artwork, set_hint;
    int minimum, maximum;
    const char *axis_labels[2];
    void (*read)(int values[2]);
    /* Preview one axis of `values` that differs from the current values
     * (one stock apply); 0 when stock refused it while a change is pending. */
    int (*apply)(const int values[2]);
    void (*format)(const int values[2], struct Focal_Text *caption);
};
struct Focal_ShiftGridContent {
    struct Focal_Row title;
    struct Focal_TitleArtwork mode_artwork;
    struct Focal_Text caption;
    struct Focal_FooterHint hint;
    unsigned int artwork;
    int values[2], minimum, maximum;
};
struct Focal_ShiftGridProps {
    struct Focal_ShiftGridContent content;
    const struct Focal_KeyActionRowDelegate *delegate;
    void *context;
};
/* Move `values` one step in `direction` (enum Focal_Direction), within
 * the grid; 1 when they changed. */
int Focal_ShiftGrid_move(const struct Focal_ShiftGrid *grid, int values[2],
                          unsigned int direction);
void Focal_ShiftGrid(struct Focal_ShiftGridProps props);
#define FOCAL_SHIFT_GRID(...) Focal_ShiftGrid((struct Focal_ShiftGridProps){__VA_ARGS__})
#endif
