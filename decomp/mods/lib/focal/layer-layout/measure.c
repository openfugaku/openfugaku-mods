#include "focal_layer_layout.h"
#include "x70_glyphs.h"

Clay_Dimensions Focal_LayerLayout_measureGlyphs(Clay_StringSlice text,
                                                Clay_TextElementConfig *config,
                                                void *glyphs)
{
    int width = x70_glyphs_measure((const struct x70_glyphs *)glyphs,
                                  text.chars, text.length > 0 ? (unsigned int)text.length : 0u,
                                  x70_glyphs_font_size(config->fontId, config->fontSize),
                                  config->letterSpacing * X70_GLYPH_SUBPIXEL);
    Clay_Dimensions dimensions = {(float)width / X70_GLYPH_SUBPIXEL, (float)config->fontSize};
    return dimensions;
}
