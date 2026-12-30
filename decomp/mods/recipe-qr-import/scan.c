#if defined(XPP_TARGET)
/* The XPP observer calls copyFrame in interrupt context (lib/live-view-handoff). */
#pragma GCC target("general-regs-only")
#endif
#include "scan.h"
#include "payload.h"
#include "fm_qr_scanner.h"
#include "x70_lifetime.h"
#include "fm_task_stack.h"

_Static_assert(FM_RECIPE_QR_PIXEL_BYTES(720, 480) == FM_QR_SCANNER_PIXEL_BYTES(720, 480), "pixels");

struct FM_RecipeQrScan {
    struct FM_QrScanner *scanner;
    int width;
    int height;
    void *own_pixels;
    struct FM_RecipeQrPayload payload;
    /* quirc_decode holds a QUIRC_MAX_PAYLOAD-byte datastream plus ECC
     * scratch on the stack. Keep it off the stock timer task's stack. */
    uint64_t decode_stack[2048];
};

static struct FM_RecipeQrScan *create(int width, int height, void *pixels)
{
    if (width <= 0 || width % 2 || height <= 0)
        return NULL;
    struct FM_RecipeQrScan *scan = x70_malloc(sizeof(*scan));
    if (!scan)
        return NULL;

    scan->own_pixels = pixels ? NULL : x70_malloc((unsigned int)FM_RECIPE_QR_PIXEL_BYTES(width, height));
    scan->scanner = FM_QrScanner_create(width, height, pixels ? pixels : scan->own_pixels);
    if (!scan->scanner) {
        x70_free(scan->own_pixels);
        x70_free(scan);
        return NULL;
    }
    scan->width = width;
    scan->height = height;
    return scan;
}

static void destroy(struct FM_RecipeQrScan *scan)
{
    FM_QrScanner_destroy(scan->scanner);
    x70_free(scan->own_pixels);
    x70_free(scan);
}

static int copy_frame(struct FM_RecipeQrScan *scan, const uint8_t *pixels,
                      size_t stride)
{
    if (!pixels || stride < (size_t)scan->width * 2)
        return 0;

    uint8_t *luma = FM_QrScanner_begin(scan->scanner);
#ifdef XPP_TARGET
    /* XPP live view: the scanner is half the source width, so decimate 2x2
     * (the top-left luma of each block) instead of copying the left part.
     * The source row stride is then twice the scanner row's 2-byte stride. */
    if (stride == (size_t)scan->width * 4) {
        for (int y = 0; y < scan->height; ++y) {
            const uint8_t *row = pixels + (size_t)y * 2 * stride;
            for (int x = 0; x < scan->width; ++x)
                *luma++ = row[x * 4];
        }
        return 1;
    }
#endif
    for (int y = 0; y < scan->height; ++y) {
        const uint8_t *pair = pixels + (size_t)y * stride;
        for (int x = 0; x < scan->width; x += 2, pair += 4) {
            *luma++ = pair[0];
            *luma++ = pair[1];
        }
    }
    return 1;
}

static int detect(struct FM_RecipeQrScan *scan)
{
    return FM_QrScanner_detect(scan->scanner);
}

struct read_context {
    struct FM_QrScanner *scanner;
    int index;
    const uint8_t *payload;
    size_t length;
};

static void read_on_stack(void *argument)
{
    struct read_context *context = argument;
    context->payload = FM_QrScanner_read(context->scanner, context->index,
                                         &context->length);
}

static const char *read_recipe(struct FM_RecipeQrScan *scan, int index,
                               struct FM_QrResult *result)
{
    struct read_context context = { .scanner = scan->scanner, .index = index };
    FM_Tasks_callOnStack(scan->decode_stack + 2048, read_on_stack, &context);
    result->code = context.payload;
    result->code_length = context.length;
    result->length = context.payload
        ? FM_RecipeQr_decodePayload(&scan->payload, context.payload,
                                    context.length, result->settings_id)
        : -1;
    return result->length > 0 ? scan->payload.json : NULL;
}

#ifdef XPP_TARGET
static const uint8_t *read_raw(struct FM_RecipeQrScan *scan, int index, int *length)
{
    struct read_context context = { .scanner = scan->scanner, .index = index };
    FM_Tasks_callOnStack(scan->decode_stack + 2048, read_on_stack, &context);
    *length = context.payload ? (int)context.length : -1;
    return context.payload;
}
#endif

const struct FM_RecipeQrImport fm_extension_exports = {
    .create = create,
    .destroy = destroy,
    .copyFrame = copy_frame,
    .detect = detect,
    .read = read_recipe,
#ifdef XPP_TARGET
    .readRaw = read_raw,
#endif
};
