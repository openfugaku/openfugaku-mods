/* A QR symbol rendered by the pure encoder and read back through quirc. The
 * test supplies the two pieces that left this library: the allocator and the
 * stack the decoder needs. */
#include "fm_qr_scanner.h"
#include "x70_qrcode.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

static _Alignas(16) unsigned char arena[4u << 20];
static size_t arena_used;

void *FM_Quirc_malloc(size_t bytes)
{
    size_t aligned = (bytes + 15u) & ~(size_t)15u;
    if (aligned > sizeof arena - arena_used)
        return NULL;
    void *memory = arena + arena_used;
    arena_used += aligned;
    return memory;
}

void FM_Quirc_free(void *pointer)
{
    (void)pointer;
}

void *FM_Quirc_calloc(size_t count, size_t size)
{
    if (size && count > (size_t)-1 / size)
        return NULL;
    size_t bytes = count * size;
    void *memory = FM_Quirc_malloc(bytes);
    if (memory)
        memset(memory, 0, bytes);
    return memory;
}

/* White paper with the symbol in black, four quiet modules wide. */
static void render(const uint8_t *qr, uint8_t *luma, int width, int scale)
{
    int size = qrcodegen_getSize(qr);
    memset(luma, 255, (size_t)width * (size_t)width);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            if (!qrcodegen_getModule(qr, x, y))
                continue;
            for (int dy = 0; dy < scale; ++dy)
                for (int dx = 0; dx < scale; ++dx)
                    luma[(size_t)((y + 4) * scale + dy) * (size_t)width +
                         (size_t)((x + 4) * scale + dx)] = 0;
        }
}

static uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
static uint8_t scratch[qrcodegen_BUFFER_LEN_MAX];
static _Alignas(16) unsigned char pixels[FM_QR_SCANNER_PIXEL_BYTES(720, 480)];

/* lib/wifi's README counts on this: beside its pixels the scanner takes only
 * small blocks from stock's heap, which any gap the Wi-Fi driver left holds. */
static int small_beside_pixels(void)
{
    size_t before = arena_used;
    struct FM_QrScanner *scanner = FM_QrScanner_create(720, 480, pixels);
    CHECK(scanner != NULL);
    CHECK(FM_QrScanner_begin(scanner) == pixels + 720 * 480);
    CHECK(arena_used - before <= 64 * 1024);
    FM_QrScanner_destroy(scanner);
    CHECK(FM_QrScanner_create(720, 480, NULL) == NULL);
    return 0;
}

int main(void)
{
    static const char text[] = "FUJIMOD QR 42";
    CHECK(qrcodegen_encodeText(text, scratch, qr, qrcodegen_Ecc_LOW, 1, 10,
                               qrcodegen_Mask_AUTO, true));

    CHECK(!small_beside_pixels());
    int scale = 4;
    int width = (qrcodegen_getSize(qr) + 2 * 4) * scale;
    struct FM_QrScanner *scanner = FM_QrScanner_create(width, width, pixels);
    CHECK(scanner != NULL);

    uint8_t *frame = FM_QrScanner_begin(scanner);
    CHECK(frame != NULL);
    render(qr, frame, width, scale);

    int count = FM_QrScanner_detect(scanner);
    CHECK(count >= 1);

    int found = 0;
    for (int i = 0; i < count; ++i) {
        size_t length = 0;
        const uint8_t *payload = FM_QrScanner_read(scanner, i, &length);
        if (payload && length == sizeof text - 1 && memcmp(payload, text, length) == 0)
            found = 1;
    }
    CHECK(found);
    FM_QrScanner_destroy(scanner);
    return 0;
}
