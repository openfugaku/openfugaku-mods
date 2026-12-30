#ifndef FOCAL_GRID_H
#define FOCAL_GRID_H

#include <stdint.h>

#include "clay.h"
#include "focal_gesture.h"

#define FOCAL_QUICK_MENU_GRID_LAYOUT \
    .columns = 4, .inset_left = 25, .inset_top = 14, .column_gap = 48, .row_gap = 28, \
    .tile_width = 132, .tile_height = 68, .icon_size = 47

struct Focalized_MenuItem;
struct Focal_Row;
struct Focal_Theme;

struct Focal_Grid {
    unsigned short columns, inset_left, inset_top, column_gap, row_gap;
    unsigned short tile_width, tile_height, icon_size, title_glyph;
    unsigned char live, coordinates;
    void (*content)(unsigned int index, const void *context);
    const void *context;
    void (*read)(const struct Focalized_MenuItem *, struct Focal_Row *);
    void (*option)(const struct Focalized_MenuItem *, unsigned int key, struct Focal_Row *);
    int (*holder)(const struct Focalized_MenuItem *item, unsigned int key);
};

struct Focal_GridProps {
    const struct Focal_Grid *grid;
    /* `focused` is the tile drawn focused, for a grid that takes no input.
     * A grid inside a focus group names the group in `focus_group` instead:
     * each tile is then the group's member Focal_Grid_member(group, index),
     * a member only while `focusable` allows (every tile when it is 0), and
     * drawn focused when it is `focused_member` (the group's
     * Focal_FocusGroup_current). */
    unsigned int count, focused;
    uint32_t focus_group, focused_member;
    int (*focusable)(const void *context, uint32_t index);
    void (*tile)(void *context, unsigned int index, int focused);
    const struct Focal_GridDelegate *delegate;
    void *context;
    void *input_context;
};

struct Focal_GridDelegate {
    void (*tapped)(void *context, unsigned int index);
    int (*panned)(void *context, unsigned int index,
                  const struct Focal_Gesture *gesture);
};

struct Focal_GridGlyphProps {
    unsigned int index, artwork, size;
    Clay_Color color;
};

void Focal_Grid_glyph(struct Focal_GridGlyphProps props);
#define FOCAL_GRID_GLYPH(...) Focal_Grid_glyph((struct Focal_GridGlyphProps){__VA_ARGS__})
void Focal_Grid(struct Focal_GridProps props);
/* The focus group member holding tile `index` of a grid in group `group`. */
uint32_t Focal_Grid_member(uint32_t group, unsigned int index);
#define FOCAL_GRID(...) Focal_Grid((struct Focal_GridProps){__VA_ARGS__})
struct Focal_GridTileProps {
    const struct Focal_Grid *grid;
    unsigned int index, artwork;
    int focused;
    unsigned char light_focus;
};

void Focal_GridTile(struct Focal_GridTileProps props);
#define FOCAL_GRID_TILE(...) Focal_GridTile((struct Focal_GridTileProps){__VA_ARGS__})
unsigned int Focal_Grid_coordinate(char *out, const struct Focal_Grid *grid,
                                   unsigned int index);

#endif
