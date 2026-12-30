/* Stack-free packet transmission when the caller supplies a static buffer. */
#ifndef MARBLE_LED_TRANSMIT_H
#define MARBLE_LED_TRANSMIT_H
#include "marble_status_lamp.h"
#include "marble_led_packet.h"

static inline __attribute__((always_inline)) void marble_led_transmit(
    const struct marble_status_lamp *lamp, marble_lamp_write_fn write,
    volatile uint8_t *packet, uint32_t delay, unsigned field, uint32_t value)
{
    marble_led_packet(packet, field, value);
    for (unsigned slot = 0; slot < 152; ++slot) {
        unsigned green = 0, red = 0;
        if (slot < 4) green = red = 1;
        else if (slot >= 8 && !(slot & 1)) {
            unsigned bit = (slot - 8) / 2;
            red = (packet[bit / 8] >> (7 - bit % 8)) & 1;
            green = !red;
        }
        marble_lamp_show(lamp, write, green, red);
        for (uint32_t n = delay; n; --n)
            __asm__ volatile("nop\n\tnop\n\tnop\n\tnop");
    }
}

/* Describe the operation before doing any of its reads or writes. Keep the
 * loop intact so the stack-free caller needs one encoder, not seven copies. */
static inline __attribute__((always_inline)) void marble_led_operation(
    const struct marble_status_lamp *lamp, marble_lamp_write_fn write,
    volatile uint8_t *packet, uint32_t delay, uint32_t stage,
    uint32_t source, uint32_t destination, uint32_t bytes, uint32_t expected)
{
    #pragma clang loop unroll(disable)
    for (unsigned field = 24; field <= 28; ++field) {
        uint32_t value = field == 24 ? stage : field == 25 ? source :
                         field == 26 ? destination : field == 27 ? bytes : expected;
        marble_led_transmit(lamp, write, packet, delay, field, value);
    }
}
#endif
