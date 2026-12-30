#ifndef FOCAL_ARTWORK_COMPONENT_H
#define FOCAL_ARTWORK_COMPONENT_H

#include "focal_list_page.h"
#include "clay.h"

enum Focal_ArtworkKind {
    FOCAL_ARTWORK_NONE,
    FOCAL_ARTWORK_VECTOR,
    FOCAL_ARTWORK_FIXED_COLOR,
    FOCAL_ARTWORK_GLYPH,
    FOCAL_ARTWORK_CAPTION,
};

struct Focal_ResolvedArtwork {
    enum Focal_ArtworkKind kind;
    unsigned int id, width, height;
    struct Focal_Text text;
    /* Optional painted bounds within a vector's canvas, for ink-fit cells. */
    unsigned int ink_left, ink_top, ink_right, ink_bottom;
};

/* Vectors use their resolved dimensions when height is zero. Glyphs and
 * captions use the requested font size. The renderer retains authored
 * vector paints, and indicators use white ink at the requested opacity. */
struct Focal_ArtworkProps {
    const struct Focal_ResolvedArtwork *artwork;
    unsigned int index, height;
    uint16_t font;
    Clay_Color color;
};
void Focal_Artwork(struct Focal_ArtworkProps props);

#endif
