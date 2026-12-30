/* X-Processor 5 stock text.
 *
 * Stock's UI library keeps one table of texts per language and loads the
 * table of the camera's language. STOCK_TEXT_UTF16(id, line) answers a
 * line of text `id` as UTF-16, or null, and STOCK_TEXT_LINES(id) the number
 * of lines; both check the id themselves. The library is an overlay stock
 * loads after start: the byte at STOCK_TEXT_READY is 1 once it is, and
 * nothing is read before.
 *
 * Stock's font has its own places for two sorts of character, both in the
 * Unicode private use area:
 *
 * - U+E120 to U+E17E are the ASCII characters 0x20 to 0x7e in a second
 *   width (stock writes numbers and units with them). They are answered as
 *   ASCII, as the EXR II provider answers them.
 * - Every other private use character is a picture of stock's font: a tab's
 *   icon, a mode mark, a film's logo. They are answered as they are, in
 *   UTF-8, for a caller that has its own picture for one; a caller that
 *   writes with another font leaves them out.
 *
 * Lines are joined by one space.
 *
 * Every function runs on stock's UI task. Read in the emulator; nothing
 * here has run on a camera. */
#include <stdint.h>
#include "../include/target/fm_stock_resources_provider.h"
#include "stock_resources_xp5_target.generated.h"

typedef const uint16_t *(*utf16_fn)(uint64_t id, uint32_t line);
typedef int (*lines_fn)(uint64_t id);

enum {
    LINE_LIMIT = 8,
    CODE_LIMIT = 256,
    ASCII_FIRST = 0xe120,
    ASCII_LAST = 0xe17e,
    ASCII_BASE = 0xe100,
    SURROGATE_FIRST = 0xd800,
    SURROGATE_LAST = 0xdfff,
};

static const struct FM_StockResourcesCapabilities capabilities = {0, 0, 0, 0};

const struct FM_StockResourcesCapabilities *FM_StockResources_providerCapabilities(void)
{
    return &capabilities;
}

unsigned int FM_StockResources_providerLanguage(void) { return 0; }
int FM_StockResources_providerFontReady(void) { return 0; }

static int ready(void)
{
    return *(const volatile uint8_t *)(uintptr_t)STOCK_RESOURCES_XP5_UILIB_TEXT_READY == 1;
}

/* Write text `handle` as UTF-8 to `utf8` (when not null). Returns the bytes
 * the text has, or -1 when the handle names no text. */
static int walk(FM_StockResource handle, char *utf8)
{
    unsigned int used = 0, line, lines;
    int any = 0;
    if (!handle || handle > STOCK_RESOURCES_XP5_UILIB_TEXT_LAST || !ready()) return -1;
    lines = (unsigned int)((lines_fn)(uintptr_t)STOCK_RESOURCES_XP5_UILIB_TEXT_LINES)(handle);
    if (!lines || lines > LINE_LIMIT) return -1;
    for (line = 0; line < lines; ++line) {
        const uint16_t *text = ((utf16_fn)(uintptr_t)STOCK_RESOURCES_XP5_UILIB_TEXT_UTF16)(handle, line);
        unsigned int at;
        if (!text) continue;
        if (any) {
            if (utf8) utf8[used] = ' ';
            ++used;
        }
        any = 1;
        for (at = 0; at < CODE_LIMIT && text[at]; ++at) {
            unsigned int code = text[at];
            if (code >= ASCII_FIRST && code <= ASCII_LAST) code -= ASCII_BASE;
            else if (code >= SURROGATE_FIRST && code <= SURROGATE_LAST) continue;
            if (code < 0x80u) {
                if (utf8) utf8[used] = (char)code;
                used += 1;
            } else if (code < 0x800u) {
                if (utf8) {
                    utf8[used] = (char)(0xc0u | code >> 6);
                    utf8[used + 1] = (char)(0x80u | (code & 63u));
                }
                used += 2;
            } else {
                if (utf8) {
                    utf8[used] = (char)(0xe0u | code >> 12);
                    utf8[used + 1] = (char)(0x80u | ((code >> 6) & 63u));
                    utf8[used + 2] = (char)(0x80u | (code & 63u));
                }
                used += 3;
            }
        }
    }
    return any ? (int)used : -1;
}

int FM_StockResources_providerText(FM_StockResource handle, char *utf8,
                                   unsigned int capacity, unsigned int *bytes)
{
    int used = walk(handle, 0);
    if (used <= 0) return 0;
    if ((unsigned int)used >= capacity) return -1;
    (void)walk(handle, utf8);
    utf8[used] = 0;
    *bytes = (unsigned int)used;
    return 1;
}

int FM_StockResources_providerArtwork(FM_StockResource handle, struct FM_Artwork *out)
{
    (void)handle;
    (void)out;
    return -1;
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
    (void)utf8;
    (void)bytes;
    (void)pixel_height;
    (void)out;
    (void)storage;
    (void)storage_bytes;
    return -1;
}

int FM_StockResources_providerObserveLanguage(FM_StockLanguageFn fn, void *context)
{
    (void)fn;
    (void)context;
    return -1;
}
