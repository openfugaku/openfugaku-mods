#include "x70_qrcode.h"
#include "fm_qr_grid.h"

#include <assert.h>
#include <string.h>

static uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
static uint8_t scratch[qrcodegen_BUFFER_LEN_MAX];

static void check_pixels(const uint8_t *code)
{
    enum { MARGIN = FM_QR_QUIET_MODULES, MAX_SIDE = 177 + 2 * MARGIN };
    static uint32_t pixels[MAX_SIDE * MAX_SIDE];
    const int side = qrcodegen_getSize(code) + 2 * MARGIN;
    FM_QrGrid_pixels(code, pixels);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const int dark = qrcodegen_getModule(code, x - MARGIN, y - MARGIN);
            assert(pixels[y * side + x] == (dark ? 0x000000ffu : 0xffffffffu));
        }
    }
}

/* The 7x7 finder at one corner of the symbol. */
static void finder(const uint8_t *code, int x, int y)
{
    for (int row = 0; row < 7; ++row)
        for (int column = 0; column < 7; ++column) {
            int ring = row == 0 || row == 6 || column == 0 || column == 6;
            int center = row >= 2 && row <= 4 && column >= 2 && column <= 4;
            assert(qrcodegen_getModule(code, x + column, y + row) == (ring || center));
        }
}

int main(void)
{
    const char *text = "https://fujimod.example/recipe/42";
    assert(qrcodegen_encodeText(text, scratch, qr, qrcodegen_Ecc_MEDIUM, 1, 10,
                                qrcodegen_Mask_AUTO, true));
    int size = qrcodegen_getSize(qr);
    assert(size >= 21 && (size - 21) % 4 == 0);

    finder(qr, 0, 0);
    finder(qr, size - 7, 0);
    finder(qr, 0, size - 7);
    /* The timing patterns alternate along row and column 6. */
    for (int i = 8; i < size - 8; ++i)
        assert(qrcodegen_getModule(qr, i, 6) == (i % 2 == 0));
    /* The always-dark module above the lower-left finder. */
    assert(qrcodegen_getModule(qr, 8, size - 8));

    /* Text that cannot fit the requested version returns false rather than
     * writing a partial symbol. */
    char long_text[400];
    memset(long_text, 'A', sizeof long_text - 1);
    long_text[sizeof long_text - 1] = 0;
    assert(!qrcodegen_encodeText(long_text, scratch, qr, qrcodegen_Ecc_MEDIUM, 1, 2,
                                 qrcodegen_Mask_AUTO, false));

    /* Fitting and centering: four quiet modules on each side. */
    struct FM_QrGrid grid = FM_QrGrid_fit(size, 400, 300, FM_QR_QUIET_MODULES);
    assert(grid.scale == 300 / (size + 8));
    assert(grid.side == grid.scale * size);
    assert(grid.x == (400 - grid.side) / 2 && grid.y == (300 - grid.side) / 2);
    assert(FM_QrGrid_fit(21, 20, 20, 4).scale == 0);

    /* The packed bitmap helper: size byte, then modules least significant
     * bit first, one bit per module. */
    static const uint8_t packed[] = {3, 0x05, 0x00};   /* row 0: dark, light, dark */
    assert(FM_QrGrid_size(packed) == 3);
    assert(FM_QrGrid_dark(packed, 0, 0) && !FM_QrGrid_dark(packed, 1, 0));
    assert(FM_QrGrid_dark(packed, 2, 0) && !FM_QrGrid_dark(packed, 0, 1));
    assert(FM_QrGrid_runEnd(packed, 0, 0) == 1);

    /* Compare the complete module image, including the quiet zone, with
     * the accessor previously used by the Bug Report panel. */
    for (int version = qrcodegen_VERSION_MIN; version <= qrcodegen_VERSION_MAX; ++version) {
        assert(qrcodegen_encodeText("QR", scratch, qr, qrcodegen_Ecc_MEDIUM, version, version,
                                    qrcodegen_Mask_AUTO, true));
        check_pixels(qr);
    }
    return 0;
}
