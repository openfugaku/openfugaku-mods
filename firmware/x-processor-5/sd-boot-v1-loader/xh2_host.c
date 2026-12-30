/* X-H2 BODY 5.30 conditional SD0 host continuation, selected by recipe kind 9.
 * The order follows 0x13a8064 and 0x13a9db4. The busy-loop delay callback is
 * not proven equivalent to the stock scheduler's two-tick wait. */
#include "board.h"
#include "xh2_host.h"

extern void xp5_setup_lamp(int green, int red);

struct xp5_xh2_host_trace xp5_xh2_host_trace;

static uint32_t read32(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}

static uint64_t read64(uintptr_t address)
{
    return *(volatile uint64_t *)address;
}

static uint8_t read8(uintptr_t address)
{
    return *(volatile uint8_t *)address;
}

static void write32(uintptr_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

static uint16_t read16(uintptr_t address)
{
    return *(volatile uint16_t *)address;
}

static void write16(uintptr_t address, uint16_t value)
{
    *(volatile uint16_t *)address = value;
}

int xp5_xh2_host_continue(uintptr_t host_base, uintptr_t gate_address,
                          uint32_t poll_limit, sd_wait_fn delay, void *context)
{
    if (!delay || !gate_address || !poll_limit || poll_limit > 1000)
        return SD_HOST_INVALID_ARGUMENT;
    xp5_xh2_host_trace.phase = 1;
    xp5_xh2_host_trace.gate = read32(gate_address);
    uint32_t capabilities = setup_sd_host_observation_first[0];
    uintptr_t split = host_base + 0x2200;
    setup_sd_host_observation_first[1] = read32(split + 0x24);
    setup_sd_host_observation_first[2] = read32(host_base + 0x2060);
    if ((capabilities & 8u) == 0 || xp5_xh2_host_trace.gate != 0) {
        xp5_xh2_host_trace.phase = 10;
        return SD_HOST_OK;
    }

    xp5_xh2_host_trace.phase = 2;
    xp5_setup_lamp(1, 0);
    write16(split + 0x28, (read16(split + 0x28) & (uint16_t)~0xff00u) | 0xbf00u);
    write16(split + 0x3e, (read16(split + 0x3e) & (uint16_t)~7u) | 7u);
    delay(context, 5);
    write16(split + 0x2c, read16(split + 0x2c) | 4u);
    delay(context, 1);
    uint32_t present = read32(split + 0x24);
    setup_sd_host_observation_first[1] = present;
    if (present & 0x80000000u) {
        xp5_xh2_host_trace.phase = 11;
        xp5_setup_lamp(0, 1);
        uint64_t property_base = read64(0x20c1458);
        xp5_xh2_host_trace.property_base_low = (uint32_t)property_base;
        xp5_xh2_host_trace.property_base_high = (uint32_t)(property_base >> 32);
        xp5_xh2_host_trace.present_last = present;
        /* Stock 0x149b4c4 assigns this base. Refuse a different or absent
         * pointer before dereferencing property key 0x1133. */
        if (property_base != 0x27008000u) {
            xp5_xh2_host_trace.phase = 12;
            return -9;
        }
        uint32_t count = read8((uintptr_t)property_base + 0x1133);
        xp5_xh2_host_trace.property_byte = count;
        if (count == 0) {
            xp5_xh2_host_trace.phase = 13;
            return -10;
        }
        for (uint32_t attempt = 0; attempt < count; ++attempt) {
            xp5_xh2_host_trace.present_last = read32(split + 0x24);
            if (xp5_xh2_host_trace.present_last & 0x40000000u) {
                xp5_xh2_host_trace.phase = 14;
                return SD_HOST_OK;
            }
            delay(context, 10);
        }
        xp5_xh2_host_trace.phase = 15;
        return -10;
    }

    xp5_xh2_host_trace.phase = 3;
    xp5_setup_lamp(0, 1);
    uintptr_t control = host_base + 0x2094;
    uint32_t previous = read32(control);
    write32(control, (previous & 0xffff0000u) | (previous & 0xdeu) | 0x4050u);
    write32(control, read32(control) | 1u);

    xp5_xh2_host_trace.phase = 4;
    xp5_setup_lamp(1, 0);
    uint32_t attempt;
    for (attempt = 0; attempt < poll_limit; ++attempt) {
        xp5_xh2_host_trace.power_last = read32(host_base + 0x2060);
        /* Stock 0x13a9db4 waits while bit 1 is set and proceeds when clear. */
        if ((xp5_xh2_host_trace.power_last & 2u) == 0) break;
        delay(context, 1);
    }
    if (attempt == poll_limit) return -6;

    xp5_xh2_host_trace.phase = 5;
    xp5_setup_lamp(0, 1);
    uintptr_t recovery = host_base + 0x2078;
    write32(recovery, read32(recovery) & ~1u);
    delay(context, 10);
    write16(split + 0x2c, read16(split + 0x2c) & (uint16_t)~5u);

    xp5_xh2_host_trace.phase = 6;
    xp5_setup_lamp(0, 0);
    for (attempt = 0; attempt < poll_limit; ++attempt) {
        if (read32(host_base + 0x207c) & 1u) break;
        delay(context, 1);
    }
    if (attempt == poll_limit) return -7;
    write16(split + 0x3e, read16(split + 0x3e) & (uint16_t)~0x100u);
    xp5_xh2_host_trace.phase = 7;
    return SD_HOST_OK;
}
