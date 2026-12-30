#include "Artwork.h"
#include "components_internal.h"

#include <stdint.h>
#include <string.h>

void Focal_Artwork(struct Focal_ArtworkProps props)
{
    const struct Focal_ResolvedArtwork *art = props.artwork;
    if (!art) return;
    Clay_Color color = props.color;
    switch (art->kind) {
    case FOCAL_ARTWORK_FIXED_COLOR:
        color = (Clay_Color){255, 255, 255, color.a};
        /* fall through */
    case FOCAL_ARTWORK_VECTOR: {
        if (!art->width || !art->height) break;
        const unsigned int height = props.height ? props.height : art->height;
        const unsigned int width = (art->width * height + art->height / 2u) / art->height;
        CLAY(FOCAL_IDI("artwork", props.index), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
            .image = {.imageData = (void *)(uintptr_t)art->id},
            .backgroundColor = color,
        }) {}
        break;
    }
    case FOCAL_ARTWORK_GLYPH:
        FOCAL_GRID_GLYPH(.index = props.index, .artwork = art->id,
                         .size = props.height, .color = color);
        break;
    case FOCAL_ARTWORK_CAPTION: {
        const Clay_String model = Focal_modelString(&art->text);
        if (!model.length) break;
        /* The resolved artwork can be local to the caller. */
        char *text = Focal_layoutText((unsigned int)model.length);
        if (!text) break;
        memcpy(text, model.chars, (size_t)model.length);
        CLAY_TEXT(((Clay_String){.chars = text, .length = model.length}),
            CLAY_TEXT_CONFIG({.fontSize = props.height, .fontId = props.font, .textColor = color,
                              .wrapMode = CLAY_TEXT_WRAP_NONE}));
        break;
    }
    case FOCAL_ARTWORK_NONE:
        break;
    }
}
