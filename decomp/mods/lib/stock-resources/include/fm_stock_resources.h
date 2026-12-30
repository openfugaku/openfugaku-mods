#ifndef FM_STOCK_RESOURCES_H
#define FM_STOCK_RESOURCES_H

#include <stdint.h>

/* An opaque stock handle. A feature carries one in FM_Text.resource or
 * FM_Icon.value and never constructs one. 0 means none. */
#ifndef FM_STOCK_RESOURCE_DEFINED
#define FM_STOCK_RESOURCE_DEFINED
typedef uint32_t FM_StockResource;
#endif

struct FM_StockPath {
    const float *points;            /* x, y pairs in artwork coordinates */
    unsigned int count;
    unsigned int paint;             /* placeholder paint slot */
};

struct FM_Artwork {
    const struct FM_StockPath *paths;
    unsigned int path_count;
    unsigned int width;
    unsigned int height;
};

struct FM_StockResourcesCapabilities {
    unsigned char font_rasterization;
    unsigned char vector_artwork;
    unsigned char language_notice;
    unsigned int language;          /* nonzero; 0 unknown */
};

const struct FM_StockResourcesCapabilities *FM_StockResources_capabilities(void);
/* The camera's UI language: the stock language setting's value plus one
 * (the firmware's BKUP_LANGUAGE_* numbering), 0 when unknown. */
unsigned int FM_StockResources_language(void);
int FM_StockResources_fontReady(void);

/* 1 written, 0 not text in this language, -1 capacity too small. */
int FM_StockResources_text(FM_StockResource handle, char *utf8,
                           unsigned int capacity, unsigned int *bytes);
/* 1 paths, 0 fixed bitmap only, -1 not artwork. */
int FM_StockResources_artwork(FM_StockResource handle, struct FM_Artwork *out);
int FM_StockResources_artworkPixels(FM_StockResource handle, unsigned int width,
                                    unsigned int height, void *argb,
                                    unsigned int stride);

struct FM_StockGlyphBitmap {
    unsigned int width, height, stride, advance;
    int baseline;
    unsigned char *coverage;        /* in caller storage */
};
/* 1 drawn, 0 storage too small, -1 unsupported. */
int FM_StockResources_rasterize(const char *utf8, unsigned int bytes,
                                unsigned int pixel_height,
                                struct FM_StockGlyphBitmap *out,
                                void *storage, unsigned int storage_bytes);

typedef void (*FM_StockLanguageFn)(unsigned int language, void *context);
int FM_StockResources_observeLanguage(FM_StockLanguageFn fn, void *context);

#endif
