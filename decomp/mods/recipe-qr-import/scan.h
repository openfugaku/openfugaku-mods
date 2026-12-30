#ifndef FM_RECIPE_QR_SCAN_H
#define FM_RECIPE_QR_SCAN_H

#include <stddef.h>
#include <stdint.h>

struct FM_RecipeQrScan;
struct FM_QrResult {
    /* Borrowed until the next decode. Never log unrecognized QR data. */
    const uint8_t *code;
    size_t code_length;
    int length;
    char settings_id[65];
};

/* The one large buffer of a scan, for a caller that keeps it between scans. */
#define FM_RECIPE_QR_PIXEL_BYTES(width, height) ((size_t)(width) * (size_t)(height) * 2u)

struct FM_RecipeQrImport {
    /* pixels is the caller's FM_RECIPE_QR_PIXEL_BYTES, kept until destroy,
     * or null to have the scan allocate its own. */
    struct FM_RecipeQrScan *(*create)(int width, int height, void *pixels);
    void (*destroy)(struct FM_RecipeQrScan *scan);
    /* Copy a finished Y0 Y1 Cb Cr frame while its source is still owned. */
    int (*copyFrame)(struct FM_RecipeQrScan *scan, const uint8_t *pixels,
                     size_t stride);
    /* Run detection on the worker after the frame has been copied. */
    int (*detect)(struct FM_RecipeQrScan *scan);
    /* Decoded JSON remains valid until the next call or destruction. */
    const char *(*read)(struct FM_RecipeQrScan *scan, int index, struct FM_QrResult *result);
#ifdef XPP_TARGET
    /* XPP only: the raw decoded QR text (the share URL), valid until the
     * next read or destruction. The XPP backend validates it with `read`
     * above and hands the URL text itself to its caller. */
    const uint8_t *(*readRaw)(struct FM_RecipeQrScan *scan, int index, int *length);
#endif
};

#endif
