#include "x70_lifetime.h"
#include "fm_base64url.h"
#include "fm_heatshrink.h"
#include "share.h"
#include "x70_json.h"
#include "x70_qrcode.h"

#include <string.h>

#define QR_URL_CAPACITY 2332
#define QR_PREFIX_LENGTH (sizeof(FM_RECIPE_QR_URL_PREFIX) - 1)
#define COMPRESSED_CAPACITY ((QR_URL_CAPACITY - 1 - QR_PREFIX_LENGTH) * 3 / 4)

struct scratch {
    heatshrink_encoder encoder;
    uint8_t compressed[COMPRESSED_CAPACITY];
    char url[QR_URL_CAPACITY];
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
};

/* Keep the saved JSON's fields, including attribution and processor
 * overrides. Remove only JSON whitespace outside strings. */
static size_t minify(char *json, size_t length)
{
    size_t write = 0;
    int quoted = 0, escaped = 0;
    for (size_t read = 0; read < length; ++read) {
        char ch = json[read];
        if (!quoted && (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')) continue;
        json[write++] = ch;
        if (escaped) escaped = 0;
        else if (quoted && ch == '\\') escaped = 1;
        else if (ch == '"') quoted = !quoted;
    }
    return write;
}

static size_t compress(struct scratch *scratch, char *json, size_t length)
{
    size_t consumed = 0, written = 0, count;
    heatshrink_encoder *encoder = &scratch->encoder;
    heatshrink_encoder_reset(encoder);
    for (;;) {
        if (consumed < length) {
            if (heatshrink_encoder_sink(encoder, (uint8_t *)json + consumed,
                                        length - consumed, &count) < 0) return 0;
            consumed += count;
        } else {
            HSE_finish_res status = heatshrink_encoder_finish(encoder);
            if (status == HSER_FINISH_DONE) return written;
            if (status < 0) return 0;
        }
        HSE_poll_res status;
        do {
            if (written == sizeof scratch->compressed) return 0;
            status = heatshrink_encoder_poll(encoder, scratch->compressed + written,
                                             sizeof scratch->compressed - written, &count);
            if (status < 0) return 0;
            written += count;
        } while (status == HSER_POLL_MORE);
    }
}

int FM_RecipeQr_encode(char *json, int length, uint8_t output[FM_RECIPE_QR_CAPACITY])
{
    int start, bytes;
    size_t compressed;
    struct scratch *scratch;

    if (x70_json_section(json, length, "", &start, &bytes) != 1) return 0;
    scratch = x70_malloc(sizeof *scratch);
    if (!scratch) return 0;
    compressed = compress(scratch, json + start, minify(json + start, (size_t)bytes));
    if (compressed) {
        memcpy(scratch->url, FM_RECIPE_QR_URL_PREFIX, QR_PREFIX_LENGTH);
        FM_Base64Url_encode(scratch->url + QR_PREFIX_LENGTH, scratch->compressed, compressed);
        compressed = qrcodegen_encodeText(scratch->url, scratch->qr, output, qrcodegen_Ecc_MEDIUM,
                                           qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                                           qrcodegen_Mask_AUTO, true);
    }
    x70_free(scratch);
    return (int)compressed;
}

_Static_assert(FM_RECIPE_QR_CAPACITY == qrcodegen_BUFFER_LEN_MAX, "QR buffer layout");
