#include "../../include/fm_sd_early.h"
#include "fm_sd_protocol.h"

#define R8(o) (*(volatile uint8_t *)(0xfff50000u + (o)))
#define R16(o) (*(volatile uint16_t *)(0xfff50000u + (o)))
#define R32(o) (*(volatile uint32_t *)(0xfff50000u + (o)))
#define POLLS 100000u
static int present(uint32_t mask, uint32_t value)
{
    unsigned int n;
    for (n = 0; n < POLLS; ++n) {
        if (R16(0x30) & 0x8000) return -5;
        if ((R32(0x24) & mask) == value) return 0;
    }
    return -110;
}
static int complete(uint16_t bit)
{
    unsigned int n;
    for (n = 0; n < POLLS; ++n) {
        uint16_t status = R16(0x30);
        if (status & 0x8000) return -5;
        if (status & bit) { R16(0x30) = bit; return 0; }
    }
    return -110;
}
static int command(uint32_t request, uint32_t argument, uint32_t *response)
{
    int result = present(3, 0);
    if (result) return result;
    R16(0x30) = 0xffff;
    R16(0x32) = 0xffff;
    R32(8) = argument;
    R32(12) = request;
    result = complete(1);
    if (!result && response) *response = R32(0x10);
    return result;
}
static int clock(uint16_t divider)
{
    unsigned int n;
    R16(0x2c) &= (uint16_t)~4;
    R16(0x2c) = divider | 1;
    for (n = 0; n < POLLS; ++n)
        if (R16(0x2c) & 2) { R16(0x2c) |= 4; return 0; }
    return -110;
}
static int exchange(void *context, uint32_t request, uint32_t argument, uint32_t *response)
{
    (void)context;
    int result = command(request, argument, response);
    if (result) return result;
    if (request == FM_SD_CMD55 || request == FM_SD_CMD7 ||
        request == FM_SD_ACMD6 || request == FM_SD_CMD16)
        return *response & FM_SD_R1_ERROR_MASK ? -5 : 0;
    return 0;
}

int FM_SDHost_startRead(void)
{
    unsigned int n;
    int result;
    /* EXR II ROM SD0 pad route and clock gate, before stock SD service owns it. */
    *(volatile uint32_t *)0xfff8930cu = 0xf000a000u;
    *(volatile uint32_t *)0xfff88028u = 0x80000;
    *(volatile uint32_t *)0xfff88030u = 0x200;
    R8(0x2f) = 1;
    for (n = 0; n < POLLS && (R8(0x2f) & 1); ++n) {}
    if (n == POLLS) return -110;
    result = present(0x30000, 0x30000);
    if (result) return result;
    if ((result = clock(0x440))) return result;
    R8(0x29) |= 15;
    R8(0x28) = (uint8_t)((R8(0x28) & ~0x22) | 2);
    R8(0x2e) = (uint8_t)((R8(0x2e) & ~15) | 10);
    R16(0x34) = 0xffff;
    R16(0x36) = 0xffff;
    /* Polling only: never deliver an SD interrupt to the kernel. */
    R16(0x38) = 0;
    R16(0x3a) = 0;
    result = FM_SDProtocol_powerUp(exchange, 0, -95, -110);
    if (result) return result;
    result = FM_SDProtocol_selectForRead(exchange, 0);
    if (result) return result;
    return clock(0x500);
}

int FM_SDHost_readEarly(uint32_t lba, uint32_t sectors, void *data)
{
    uint8_t *buffer = data;
    while (sectors--) {
        unsigned int i;
        int result;
        uint32_t response;
        R32(4) = 0x10200;
        /* Single block CMD17, PIO, no auto-stop and no DMA. */
        if ((result = command(0x113a0010, lba++, &response))) return result;
        if (response & FM_SD_R1_ERROR_MASK) return -5;
        if ((result = present(0x800, 0x800))) return result;
        for (i = 0; i < 128; ++i) {
            uint32_t word = R32(0x20);
            *buffer++ = (uint8_t)word;
            *buffer++ = (uint8_t)(word >> 8);
            *buffer++ = (uint8_t)(word >> 16);
            *buffer++ = (uint8_t)(word >> 24);
        }
        if ((result = complete(2))) return result;
    }
    return 0;
}

void FM_SDHost_endRead(void)
{
    /* Leave no pending status or signal before stock initializes SD0. */
    R16(0x38) = 0;
    R16(0x3a) = 0;
    R16(0x30) = 0xffff;
    R16(0x32) = 0xffff;
}
