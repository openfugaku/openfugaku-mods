/* The two-color status lamp, with the same pin writes as the SD boot v1 prelude. */
#include "sdb2.h"

static void write32(uintptr_t address, uint32_t value) { *(volatile uint32_t *)address = value; }

static void pin(const struct sdb2_binding *b, uint64_t port, int high)
{
    write32(b->lamp_pio + port * 64,
            (1u << (b->lamp_pin + 16)) | (high ? 1u << b->lamp_pin : 0));
}

static void prepare(const struct sdb2_binding *b, uint64_t port)
{
    uintptr_t base = b->lamp_pio + port * 64;
    write32(b->lamp_pio + 0x500, (1u << (port + 16)) | (1u << port));
    pin(b, port, 0);
    write32(base + 12, 3u << (b->lamp_pin * 2 + 16));
    write32(base + 8, 1u << (b->lamp_pin + 16));
    write32(base + 4, (1u << (b->lamp_pin + 16)) | (1u << b->lamp_pin));
}

void sdb2_lamp_prepare(const struct sdb2_binding *b)
{
    write32(b->lamp_clock, *(volatile uint32_t *)b->lamp_clock | (uint32_t)b->lamp_clock_mask);
    write32(b->lamp_reset, *(volatile uint32_t *)b->lamp_reset | (uint32_t)b->lamp_reset_mask);
    prepare(b, b->lamp_green);
    prepare(b, b->lamp_red);
}

void sdb2_lamp(const struct sdb2_binding *b, int green, int red)
{
    pin(b, b->lamp_green, green);
    pin(b, b->lamp_red, red);
    __asm__ volatile("dsb sy" : : : "memory");
}

/* The lamp of the shared X-H2 host continuation (board operation kind 9). */
void xp5_setup_lamp(int green, int red)
{
    sdb2_lamp((const struct sdb2_binding *)&sdb2_binding, green, red);
}
