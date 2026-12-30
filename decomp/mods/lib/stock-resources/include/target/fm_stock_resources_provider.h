#ifndef FM_STOCK_RESOURCES_PROVIDER_H
#define FM_STOCK_RESOURCES_PROVIDER_H

#include "../fm_stock_resources.h"

const struct FM_StockResourcesCapabilities *FM_StockResources_providerCapabilities(void);
unsigned int FM_StockResources_providerLanguage(void);
int FM_StockResources_providerFontReady(void);
int FM_StockResources_providerText(FM_StockResource handle, char *utf8,
                                   unsigned int capacity, unsigned int *bytes);
int FM_StockResources_providerArtwork(FM_StockResource handle, struct FM_Artwork *out);
int FM_StockResources_providerArtworkPixels(FM_StockResource handle, unsigned int width,
                                            unsigned int height, void *argb,
                                            unsigned int stride);
int FM_StockResources_providerRasterize(const char *utf8, unsigned int bytes,
                                        unsigned int pixel_height,
                                        struct FM_StockGlyphBitmap *out,
                                        void *storage, unsigned int storage_bytes);
int FM_StockResources_providerObserveLanguage(FM_StockLanguageFn fn, void *context);

#endif
