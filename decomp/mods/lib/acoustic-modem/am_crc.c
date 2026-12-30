/* CRC-16/CCITT-FALSE (SPEC 2.3): poly 0x1021, init 0xFFFF, no reflection,
 * no final XOR, MSB first. */
#include "am_private.h"

uint16_t am_crc16(const uint8_t *p, unsigned n)
{
    uint16_t crc = 0xffff;
    unsigned i;
    int bit;
    for (i = 0; i < n; i++) {
        crc ^= (uint16_t)((uint16_t)p[i] << 8);
        for (bit = 0; bit < 8; bit++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}
