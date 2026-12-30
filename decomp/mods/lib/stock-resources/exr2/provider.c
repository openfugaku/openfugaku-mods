/* EXR II stock resource handles. Stock's catalog text is a UTF-16-like
 * string whose ASCII is encoded as 0xe100 + byte; artwork ids are the
 * 0xff...... records in the body's bitmap table. */
#include "api.h"
#include "x70mod.h"
#include "x70_glyphs.h"
#include "fm_stock_resources_exr2_facts.generated.h"
#include "../include/target/fm_stock_resources_provider.h"

#define EXR2_CATALOG_LAST 0xde6u
#define EXR2_CUSTOM_FIRST 0xfd000000u
#define EXR2_CUSTOM_LAST 0xfd000001u
#define EXR2_TEXT_CACHE 0xfe000000u
#define EXR2_ARTWORK_FIRST 0xff000000u
#define EXR2_ARTWORK_LAST 0xff0006feu
#define EXR2_TEXT_LIMIT 128u

static const struct FM_StockResourcesCapabilities capabilities = {1, 0, 0, 0};

const struct FM_StockResourcesCapabilities *FM_StockResources_providerCapabilities(void)
{
    return &capabilities;
}

int ui_setting_get_current_profile_value_forward(int setting, int index);

/* The UI LANGUAGE setting's stored value (BKUP_LANGUAGE_*, Japanese is 0),
 * plus one. Stock keeps it in the main preference record, so the read is a
 * plain profile read on any task. */
unsigned int FM_StockResources_providerLanguage(void)
{
#ifdef FM_STOCK_RESOURCES_LANGUAGE_SETTING
    int language = ui_setting_get_current_profile_value_forward(FM_STOCK_RESOURCES_LANGUAGE_SETTING, 0);
    return language >= 0 ? (unsigned int)language + 1u : 0u;
#else
    return 0u;
#endif
}
int FM_StockResources_providerFontReady(void) { return 0; }

static int textHandle(FM_StockResource handle)
{
    return (handle >= 1u && handle <= EXR2_CATALOG_LAST) ||
        (handle >= EXR2_CUSTOM_FIRST && handle <= EXR2_CUSTOM_LAST) ||
        handle == EXR2_TEXT_CACHE;
}

static int artworkHandle(FM_StockResource handle)
{
    return handle >= EXR2_ARTWORK_FIRST && handle <= EXR2_ARTWORK_LAST;
}

int FM_StockResources_providerText(FM_StockResource handle, char *utf8,
                                   unsigned int capacity, unsigned int *bytes)
{
    static char decoded[385];
    const unsigned short *text;
    unsigned int index, length = 0;
    if (!textHandle(handle)) return 0;
    /* ov48b_resource_text also answers 0xff...... bitmap records with their
     * GVFF bytes; the handle range test above keeps those out. */
    text = ov48b_resource_text(handle, 0);
    if (!text) return 0;
    for (index = 0; text[index] && index < EXR2_TEXT_LIMIT; ++index) {
        unsigned int code = text[index];
        if (code >= 0xe100u && code <= 0xe1ffu) code -= 0xe100u;
        if (code < 0x80u) decoded[length++] = (char)code;
        else {
            if (code >= 0x800u) decoded[length++] = (char)(0xe0u | code >> 12);
            decoded[length++] = (char)((code >= 0x800u ? 0x80u : 0xc0u) |
                                       ((code >> 6) & 63u));
            decoded[length++] = (char)(0x80u | (code & 63u));
        }
    }
    decoded[length] = 0;
    ++length;
    *bytes = length;
    if (capacity < length) return -1;
    for (index = 0; index < length; ++index) utf8[index] = decoded[index];
    return 1;
}

int FM_StockResources_providerArtwork(FM_StockResource handle, struct FM_Artwork *out)
{
    if (!artworkHandle(handle)) return -1;
    /* The EXR II table's records are GVFF/OpenVG artwork; this provider does
     * not yet expose them as paths. Report the bitmap's size and leave the
     * path list empty; vector_artwork is false. */
    out->paths = 0;
    out->path_count = 0;
    out->width = ov48b_bitmap_width(handle);
    out->height = ov48b_bitmap_height(handle);
    return out->width && out->height ? 0 : -1;
}

int FM_StockResources_providerArtworkPixels(FM_StockResource handle, unsigned int width,
                                            unsigned int height, void *argb,
                                            unsigned int stride)
{
    (void)handle;
    (void)width;
    (void)height;
    (void)argb;
    (void)stride;
    return -1;
}

int FM_StockResources_providerRasterize(const char *utf8, unsigned int bytes,
                                        unsigned int pixel_height,
                                        struct FM_StockGlyphBitmap *out,
                                        void *storage, unsigned int storage_bytes)
{
    const struct x70_glyph_rasterizer *rasterizer = x70_glyphs_rasterizer();
    const char *cursor, *end = utf8 + bytes;
    void *context = 0;
    int pen = 0, right = 0, top = 0, bottom = 0, have_ink = 0, result;
    unsigned int width, height;
    if (!rasterizer) return -1;
    result = rasterizer->begin(utf8, bytes, pixel_height, &context);
    if (result) return result;
    cursor = utf8;
    while (cursor < end) {
        unsigned int code = x70_utf8_next(&cursor, end);
        struct x70_glyph_bitmap *cell = 0;
        int left, cell_top, cell_bottom;
        if (rasterizer->rasterize(code, pixel_height, &cell, context) || !cell) {
            result = -1;
            break;
        }
        left = pen + cell->left;
        cell_top = -cell->top;
        cell_bottom = cell_top + (int)cell->height;
        if (cell->width && cell->height) {
            if (!have_ink) {
                top = cell_top;
                bottom = cell_bottom;
                have_ink = 1;
            } else {
                if (cell_top < top) top = cell_top;
                if (cell_bottom > bottom) bottom = cell_bottom;
            }
            if (left + (int)cell->width > right) right = left + (int)cell->width;
        }
        pen += (int)(cell->advance / X70_GLYPH_SUBPIXEL);
        if (pen > right) right = pen;
    }
    {
        int ending = rasterizer->end(context);
        if (ending) result = ending;
    }
    if (result) return result;
    width = (unsigned int)right;
    height = have_ink ? (unsigned int)(bottom - top) : 0;
    out->width = width;
    out->height = height;
    out->stride = width;
    out->advance = (unsigned int)pen;
    out->baseline = have_ink ? -top : 0;
    out->coverage = storage;
    if ((unsigned long long)width * height > storage_bytes) return 0;
    if (!width || !height) return 1;

    /* The backend's cell storage is reused by the next rasterize, so a
     * second pass lays the completed run into the caller's buffer once the
     * union's origin is known. */
    result = rasterizer->begin(utf8, bytes, pixel_height, &context);
    if (result) return result;
    pen = 0;
    cursor = utf8;
    while (cursor < end) {
        unsigned int code = x70_utf8_next(&cursor, end);
        struct x70_glyph_bitmap *cell = 0;
        unsigned int x, y;
        if (rasterizer->rasterize(code, pixel_height, &cell, context) || !cell) {
            result = -1;
            break;
        }
        x = (unsigned int)(pen + cell->left);
        y = (unsigned int)(-cell->top - top);
        if (cell->width && cell->height) {
            unsigned int row, column;
            if (!cell->alpha || x + cell->width > width || y + cell->height > height) {
                result = -1;
                break;
            }
            for (row = 0; row < cell->height; ++row)
                for (column = 0; column < cell->width; ++column)
                    ((unsigned char *)storage)[(y + row) * width + x + column] =
                        cell->alpha[row * cell->width + column];
        }
        pen += (int)(cell->advance / X70_GLYPH_SUBPIXEL);
    }
    {
        int ending = rasterizer->end(context);
        if (ending) result = ending;
    }
    return result ? result : 1;
}

int FM_StockResources_providerObserveLanguage(FM_StockLanguageFn fn, void *context)
{
    (void)fn;
    (void)context;
    return -1;
}
