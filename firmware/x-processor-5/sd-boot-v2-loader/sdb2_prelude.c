/* Before the stock setup: the boot ROM entered us from the SD card with the MMU off and the
 * serial NOR controller untouched. Set it up as the ROM's flash path does and copy the installed
 * header and setup. Without a usable setup nothing can start: red blinks, until the battery and
 * the SD card are removed. */
#include "sdb2.h"

/* The four words the boot ROM scans its flash sampling settings against. */
static const uint32_t scan_prefix[4] = {0xffffffff, 0, 0xaaaaaaaa, 0x55555555};

static void wait(void)
{
    for (volatile unsigned n = 0; n < 1000000; ++n) __asm__ volatile("nop");
}

static void halt(const struct sdb2_binding *b, unsigned count) __attribute__((noreturn));
static void halt(const struct sdb2_binding *b, unsigned count)
{
    for (;;) {
        for (unsigned n = 0; n < count; ++n) {
            sdb2_lamp(b, 0, 1);
            wait();
            sdb2_lamp(b, 0, 0);
            wait();
        }
        wait();
        wait();
        wait();
    }
}

/* Returns the address to enter: the setup's copy. */
uint64_t sdb2_prelude(void)
{
    const struct sdb2_binding *b = (const struct sdb2_binding *)&sdb2_binding;
    uint64_t el, sctlr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr));
    if (el != 12 || sctlr & 0x1005 || b->abi != SDB2_BINDING_ABI || !b->flash.poll_limit
            || b->flash.poll_limit > UINT32_MAX || b->lamp_green >= 16 || b->lamp_red >= 16
            || b->lamp_green == b->lamp_red || b->lamp_pin >= 8)
        for (;;) __asm__ volatile("wfi");
    sdb2_lamp_prepare(b);
    sdb2_lamp(b, 1, 0);
    /* 1: flash initialization or scan. */
    if (xp5_flash_initialize(&b->flash)) halt(b, 1);
    for (unsigned n = 0; n < 6; ++n)
        *(volatile uint32_t *)(uintptr_t)b->pins[2 * n] = (uint32_t)b->pins[2 * n + 1];
    if (xp5_flash_scan(&b->flash, scan_prefix)) halt(b, 1);
    /* 2: header operations, 3: unstable flash reads, 4: setup length. */
    int result = sdb2_copy_stock(b, (uintptr_t)sdb2_initialize);
    if (result < 0) halt(b, (unsigned)-result);
    return b->setup_base;
}
