/* X-T5 4.32: prepare NOR for stock setup, then replace its DMA result. */
#include "sdb2.h"
#include "x70_checksum.h"

extern const struct sdb2_binding binding;
extern const uint32_t header[], block_crc, image_crc;
extern const uint8_t image[], stack_bottom[], rescue_stack_top[], source[], ram[];

static void delay_ms(uint32_t ms)
{
    ((void (*)(uint32_t))(uintptr_t)binding.delay)(ms * 1000u);
}

static void wait(unsigned count)
{
    if (count >= 4) {
        delay_ms(400);
        return;
    }
    for (volatile unsigned n = 0; n < 1000000; ++n) __asm__ volatile("nop");
}

static void halt(unsigned count)
{
    for (;;) {
        for (unsigned n = 0; n < count; ++n) {
            sdb2_lamp(&binding, 0, 1);
            wait(count);
            sdb2_lamp(&binding, 0, 0);
            wait(count);
        }
        wait(count);
        wait(count);
        wait(count);
    }
}

static uint32_t nor_crc(void)
{
    uint32_t chunk[64], crc = 0;
    for (uintptr_t offset = 0; offset < 0x20000; offset += sizeof(chunk)) {
        for (unsigned i = 0; i < 64; ++i)
            chunk[i] = sdb2_load32(binding.flash.aperture + offset + 4 * i);
        crc = x70_crc32_update(crc, chunk, sizeof(chunk));
    }
    return crc;
}

static uint32_t card_crc(void)
{
    uint32_t crc = x70_crc32(image, (uintptr_t)stack_bottom - (uintptr_t)image);
    /* entry.S checked every byte before overwriting this padding. */
    const uint64_t padding = UINT64_MAX;
    for (uintptr_t p = (uintptr_t)stack_bottom; p < (uintptr_t)rescue_stack_top; p += 8)
        crc = x70_crc32_update(crc, &padding, 8);
    return x70_crc32_update(crc, rescue_stack_top, (uintptr_t)&image_crc - (uintptr_t)rescue_stack_top);
}

uintptr_t rescue_prelude(uint64_t stack_padding)
{
    uint64_t el, sctlr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el != 12) for (;;) __asm__ volatile("wfi");
    __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr));
    if (sctlr & 0x1005) for (;;) __asm__ volatile("wfi");
    sdb2_lamp_prepare(&binding);
    sdb2_lamp(&binding, 1, 0);
    if (stack_padding != UINT64_MAX || card_crc() != image_crc) halt(3);
    const struct xp5_flash_boot *flash = &binding.flash;
    if (xp5_flash_initialize(flash)) halt(1);
    for (unsigned n = 0; n < 12; n += 2)
        sdb2_store32(binding.pins[n], binding.pins[n + 1]);
    if (xp5_flash_scan(flash, header)) halt(1);
    for (unsigned n = 0; n < SDB2_HEADER_SIZE / 4; ++n)
        sdb2_store32(binding.header_copy + n * 4, header[n]);
    if (xp5_flash_header(header, 4, flash->poll_limit)) halt(1);
    /* Check the setup register tables at the clock selected by the header. */
    uint32_t crc = nor_crc();
    if (crc != block_crc) halt(nor_crc() == crc ? 2 : 1);
    __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" : : : "memory");
    return binding.setup_base + 0x50;
}

void rescue_copy(void)
{
    if (x70_crc32(source, binding.reset_size) != binding.reset_crc32) halt(4);
    for (uintptr_t i = 0; i < binding.reset_size; i += 4)
        sdb2_store32(i, sdb2_load32((uintptr_t)source + i));
    sdb2_publish(0, binding.reset_size);
    if (x70_crc32(ram, binding.reset_size) != binding.reset_crc32) halt(5);
    for (unsigned n = 0; n < 2; ++n) {
        sdb2_lamp(&binding, 0, 0);
        delay_ms(300);
        sdb2_lamp(&binding, 1, 0);
        delay_ms(300);
    }
    sdb2_lamp(&binding, 0, 0);
}
