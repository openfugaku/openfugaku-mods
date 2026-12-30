#include <assert.h>
#include <string.h>

#include "target/fm_stock_resources_provider.h"

static const char text[] = "IMAGE QUALITY";
static unsigned int notices;
static unsigned int observed_language;

const struct FM_StockResourcesCapabilities *FM_StockResources_providerCapabilities(void)
{
    static const struct FM_StockResourcesCapabilities capabilities = {1, 1, 1, 2};
    return &capabilities;
}

unsigned int FM_StockResources_providerLanguage(void) { return 2; }
int FM_StockResources_providerFontReady(void) { return 1; }

int FM_StockResources_providerText(FM_StockResource handle, char *utf8,
                                   unsigned int capacity, unsigned int *bytes)
{
    unsigned int length = (unsigned int)sizeof text;
    if (handle != 0x1234u) return 0;
    *bytes = length;
    if (capacity < length) return -1;
    memcpy(utf8, text, length);
    return 1;
}

static const float points[] = {0, 0, 1, 0, 1, 1};
static const struct FM_StockPath path = {points, 3, 1};

int FM_StockResources_providerArtwork(FM_StockResource handle, struct FM_Artwork *out)
{
    if (handle != 0x1235u) return 0;
    out->paths = &path;
    out->path_count = 1;
    out->width = 16;
    out->height = 12;
    return 1;
}

int FM_StockResources_providerArtworkPixels(FM_StockResource handle, unsigned int width,
                                            unsigned int height, void *argb,
                                            unsigned int stride)
{
    (void)stride;
    if (handle != 0x1235u || width != 16 || height != 12) return -1;
    memset(argb, 0xff, width * height * 4u);
    return 1;
}

int FM_StockResources_providerRasterize(const char *utf8, unsigned int bytes,
                                        unsigned int pixel_height,
                                        struct FM_StockGlyphBitmap *out,
                                        void *storage, unsigned int storage_bytes)
{
    (void)utf8;
    if (bytes != sizeof text - 1 || pixel_height != 24) return -1;
    if (storage_bytes < 64) return 0;
    out->width = 8;
    out->height = 8;
    out->stride = 8;
    out->advance = 8;
    out->baseline = 6;
    out->coverage = storage;
    return 1;
}

int FM_StockResources_providerObserveLanguage(FM_StockLanguageFn fn, void *context)
{
    ++notices;
    fn(3, context);
    return 0;
}

static void language_changed(unsigned int language, void *context)
{
    observed_language = language;
    *(int *)context += 1;
}

int main(void)
{
    char buffer[32];
    unsigned int bytes = 0;
    struct FM_Artwork artwork;
    struct FM_StockGlyphBitmap glyph;
    unsigned char storage[64];
    unsigned int argb[16 * 12];
    int context = 0;

    assert(FM_StockResources_capabilities()->language == 2);
    assert(FM_StockResources_language() == 2 && FM_StockResources_fontReady());
    assert(FM_StockResources_text(0x1234u, buffer, sizeof buffer, &bytes) == 1);
    assert(bytes == sizeof text && !strcmp(buffer, text));
    assert(FM_StockResources_text(0x1234u, buffer, 4, &bytes) == -1 && bytes == sizeof text);
    assert(FM_StockResources_text(1, buffer, sizeof buffer, &bytes) == 0);

    assert(FM_StockResources_artwork(0x1235u, &artwork) == 1);
    assert(artwork.path_count == 1 && artwork.width == 16);
    assert(FM_StockResources_artwork(1, &artwork) == 0);
    assert(FM_StockResources_artworkPixels(0x1235u, 16, 12, argb, 64) == 1);
    assert(argb[0] == 0xffffffffu);

    assert(FM_StockResources_rasterize(text, sizeof text - 1, 24, &glyph, storage,
                                       sizeof storage) == 1);
    assert(glyph.coverage == storage && glyph.advance == 8);
    assert(FM_StockResources_rasterize(text, sizeof text - 1, 24, &glyph, storage, 8) == 0);
    assert(FM_StockResources_rasterize(text, sizeof text - 1, 23, &glyph, storage,
                                       sizeof storage) == -1);

    assert(FM_StockResources_observeLanguage(language_changed, &context) == 0);
    assert(notices == 1 && observed_language == 3 && context == 1);
    assert(FM_StockResources_observeLanguage(0, &context) == -1);
    return 0;
}
