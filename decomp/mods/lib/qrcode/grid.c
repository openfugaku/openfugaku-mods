#include "fm_qr_grid.h"

void FM_QrGrid_pixels(const uint8_t *qr, uint32_t *pixels)
{
    const int size = FM_QrGrid_size(qr);
    for (int y = -FM_QR_QUIET_MODULES; y < size + FM_QR_QUIET_MODULES; ++y) {
        for (int x = -FM_QR_QUIET_MODULES; x < size + FM_QR_QUIET_MODULES; ++x) {
            const int dark = x >= 0 && x < size && y >= 0 && y < size &&
                FM_QrGrid_dark(qr, x, y);
            *pixels++ = dark ? 0x000000ffu : 0xffffffffu;
        }
    }
}
