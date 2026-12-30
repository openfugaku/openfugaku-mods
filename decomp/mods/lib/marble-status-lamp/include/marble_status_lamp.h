/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef MARBLE_STATUS_LAMP_H
#define MARBLE_STATUS_LAMP_H

#include <stdint.h>

struct marble_status_lamp {
    uintptr_t pio_base;
    unsigned green_port, red_port, pin;
};

typedef void (*marble_lamp_write_fn)(uintptr_t address, uint32_t value);

static inline __attribute__((always_inline)) void marble_lamp_drive(const struct marble_status_lamp *lamp,
                                    marble_lamp_write_fn write,
                                    unsigned port, int high)
{
    write(lamp->pio_base + port * 0x40u,
          (1u << (lamp->pin + 16)) | (high ? 1u << lamp->pin : 0));
}

static inline __attribute__((always_inline)) void marble_lamp_prepare_port(const struct marble_status_lamp *lamp,
                                           marble_lamp_write_fn write,
                                           unsigned port)
{
    uintptr_t base = lamp->pio_base + port * 0x40u;
    write(lamp->pio_base + 0x500u, (1u << (port + 16)) | (1u << port));
    marble_lamp_drive(lamp, write, port, 0);
    write(base + 0x0cu, 3u << (lamp->pin * 2 + 16));
    write(base + 0x08u, 1u << (lamp->pin + 16));
    write(base + 0x04u, (1u << (lamp->pin + 16)) | (1u << lamp->pin));
}

static inline __attribute__((always_inline)) int marble_lamp_prepare(const struct marble_status_lamp *lamp,
                                     marble_lamp_write_fn write)
{
    if (!write || !lamp->pio_base || lamp->pio_base % 0x1000u
            || lamp->green_port >= 16 || lamp->red_port >= 16
            || lamp->green_port == 3 || lamp->red_port == 3
            || lamp->green_port == lamp->red_port || lamp->pin >= 8)
        return 0;
    marble_lamp_prepare_port(lamp, write, lamp->green_port);
    marble_lamp_prepare_port(lamp, write, lamp->red_port);
    return 1;
}

static inline __attribute__((always_inline)) void marble_lamp_show(const struct marble_status_lamp *lamp,
                                   marble_lamp_write_fn write,
                                   int green, int red)
{
    marble_lamp_drive(lamp, write, lamp->green_port, green);
    marble_lamp_drive(lamp, write, lamp->red_port, red);
}

#endif
