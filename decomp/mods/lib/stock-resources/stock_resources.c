#include "fm_stock_resources.h"
#include "target/fm_stock_resources_provider.h"

const struct FM_StockResourcesCapabilities *FM_StockResources_capabilities(void)
{
    return FM_StockResources_providerCapabilities();
}

unsigned int FM_StockResources_language(void)
{
    return FM_StockResources_providerLanguage();
}

int FM_StockResources_fontReady(void)
{
    return FM_StockResources_providerFontReady();
}

int FM_StockResources_text(FM_StockResource handle, char *utf8,
                           unsigned int capacity, unsigned int *bytes)
{
    if (!utf8 || !bytes || !handle) return 0;
    return FM_StockResources_providerText(handle, utf8, capacity, bytes);
}

int FM_StockResources_artwork(FM_StockResource handle, struct FM_Artwork *out)
{
    if (!handle || !out) return -1;
    return FM_StockResources_providerArtwork(handle, out);
}

int FM_StockResources_artworkPixels(FM_StockResource handle, unsigned int width,
                                    unsigned int height, void *argb,
                                    unsigned int stride)
{
    if (!handle || !argb || !width || !height || stride < width * 4u) return -1;
    return FM_StockResources_providerArtworkPixels(handle, width, height, argb, stride);
}

int FM_StockResources_rasterize(const char *utf8, unsigned int bytes,
                                unsigned int pixel_height,
                                struct FM_StockGlyphBitmap *out,
                                void *storage, unsigned int storage_bytes)
{
    if (!utf8 || !bytes || !pixel_height || !out || !storage) return -1;
    return FM_StockResources_providerRasterize(utf8, bytes, pixel_height, out,
                                               storage, storage_bytes);
}

int FM_StockResources_observeLanguage(FM_StockLanguageFn fn, void *context)
{
    if (!fn) return -1;
    return FM_StockResources_providerObserveLanguage(fn, context);
}
