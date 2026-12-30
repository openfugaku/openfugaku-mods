/* Small, self-contained packets for a filmed status lamp. */
#ifndef MARBLE_LED_PACKET_H
#define MARBLE_LED_PACKET_H
#include <stdint.h>
#define MARBLE_LED_CALIBRATION UINT32_C(19088743)

static inline __attribute__((always_inline))
void marble_led_packet(volatile uint8_t *packet, unsigned field, uint32_t value)
{
    packet[0] = 'X';
    packet[1] = '5';
    packet[2] = field;
    for (unsigned i = 0; i < 4; ++i) packet[3 + i] = value >> (i * 8);
    uint32_t crc = 0xffffu;
    for (unsigned i = 0; i < 7; ++i) {
        crc ^= (uint32_t)packet[i] << 8;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = ((crc << 1) ^ ((crc & 0x8000u) ? 0x1021u : 0)) & 0xffffu;
    }
    packet[7] = crc;
    packet[8] = crc >> 8;
}
#endif
