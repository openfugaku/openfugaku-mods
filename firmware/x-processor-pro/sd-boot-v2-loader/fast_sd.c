#include "fast_sd.h"
#include "rom_bindings.generated.h"

#define SDMA 0x00u
#define BLOCK 0x04u
#define ARGUMENT 0x08u
#define TRANSFER_MODE 0x0cu
#define RESPONSE 0x10u
#define DATA_PORT 0x20u
#define PRESENT 0x24u
#define HOST_CONTROL 0x28u
#define CLOCK_CONTROL 0x2cu
#define RESET 0x2fu
#define STATUS 0x30u
#define STATUS_ENABLE 0x34u
#define SIGNAL_ENABLE 0x38u
#define AUTO_CMD_STATUS 0x3cu

#define CMD_DONE 1u
#define DATA_DONE 2u
#define DMA_BOUNDARY 8u
#define READ_READY 0x20u
#define ERROR 0x8000u
#define REQUIRED_STATUS 0x01ff802bu
#define R1_ERRORS 0xfff9a008u
#define POLL_LIMIT 100000u

#define CMD6_SWITCH 0x063a0010u
#define CMD18_AUTO_STOP 0x123a0037u
#define CMD12_ABORT 0x0cdb0000u
#define QUERY_HIGH_SPEED 1u
#define SELECT_HIGH_SPEED 0x80fffff1u
#define SELECT_DEFAULT_SPEED 0x80fffff0u

#define ROM_HOST_CONTROL 0x0f02u
#define ROM_CLOCK_CONTROL 0x0507u
/* Keep the ROM's parent. If its /10 clock is compliant with default-speed
 * SD, /6 is at most 41.7 MHz and remains within the high-speed limit. */
#define HIGH_SPEED_CLOCK 0x0307u
#define HIGH_SPEED_HOST_BIT 4u

#define REG(offset, type) (*(volatile type *)(uintptr_t)(host + (offset)))
#define WORD(offset) REG(offset, uint32_t)
#define HALF(offset) REG(offset, uint16_t)
#define BYTE(offset) REG(offset, uint8_t)

struct saved_host {
    uint32_t dma, block, argument, status_enable;
    uint16_t transfer, host, clock;
};

static int wait_idle(uintptr_t host)
{
    for (uint32_t n = 0; n < POLL_LIMIT; ++n)
        if (!(WORD(PRESENT) & 3u))
            return 1;
    return 0;
}

static int wait_status(uintptr_t host, uint32_t wanted)
{
    for (uint32_t n = 0; n < POLL_LIMIT; ++n) {
        uint32_t status = WORD(STATUS);
        if (status & ERROR)
            return 0;
        if (status & wanted) {
            WORD(STATUS) = wanted;
            return 1;
        }
    }
    return 0;
}

static int command(uintptr_t host, uint32_t word, uint32_t argument)
{
    WORD(ARGUMENT) = argument;
    WORD(TRANSFER_MODE) = word;
    return wait_status(host, CMD_DONE) && !(WORD(RESPONSE) & R1_ERRORS);
}

/* Only bytes 13 and 16 of the 64-byte CMD6 response are needed. Drain it
 * completely before checking the function bitmap and selection. */
static int switch_speed(uintptr_t host, uint32_t argument, uint32_t selected)
{
    uint32_t functions = 0, selection = 0;
    WORD(BLOCK) = 0x00010040u;
    if (!command(host, CMD6_SWITCH, argument) || !wait_status(host, READ_READY))
        return 0;
    for (uint32_t i = 0; i < 16; ++i) {
        uint32_t word = WORD(DATA_PORT);
        if (i == 3)
            functions = word >> 8;
        if (i == 4)
            selection = word & 15u;
    }
    return wait_status(host, DATA_DONE) && wait_idle(host) && selection == selected
        && (selected == 0 || (functions & 2u));
}

static int set_clock(uintptr_t host, uint16_t clock)
{
    HALF(CLOCK_CONTROL) &= (uint16_t)~6u;
    HALF(CLOCK_CONTROL) = clock & (uint16_t)~6u;
    for (uint32_t n = 0; n < POLL_LIMIT; ++n) {
        if (HALF(CLOCK_CONTROL) & 2u) {
            HALF(CLOCK_CONTROL) = clock & (uint16_t)~2u;
            return HALF(CLOCK_CONTROL) == clock;
        }
    }
    return 0;
}

static int reset_lines(uintptr_t host)
{
    BYTE(RESET) = 6u;
    for (uint32_t n = 0; n < POLL_LIMIT; ++n) {
        if (!(BYTE(RESET) & 6u)) {
            WORD(STATUS) = 0xffffffffu;
            return wait_idle(host);
        }
    }
    return 0;
}

static int stop_failed_read(uintptr_t host)
{
    /* Reset the host request so the abort can be issued even after an SDMA
     * pause. R1b busy release is checked through the DAT inhibit bit. */
    if (!reset_lines(host) || !command(host, CMD12_ABORT, 0) || !wait_idle(host))
        return 0;
    WORD(STATUS) = 0xffffffffu;
    return 1;
}

static int burst(uintptr_t host, uint32_t argument, uint32_t count, uint8_t *destination)
{
    WORD(SDMA) = (uint32_t)(uintptr_t)destination;
    /* 512-byte sectors and a 512 KiB SDMA boundary. If DMA pauses, roll
     * back to the ROM path. A partial buffer is never published. */
    WORD(BLOCK) = count << 16 | XPP_FAST_SD_BOUNDARY_SELECT << 12 | XPP_FAST_SD_SECTOR_SIZE;
    if (!command(host, CMD18_AUTO_STOP, argument))
        return 0;
    for (uint32_t n = 0; n < POLL_LIMIT; ++n) {
        uint32_t status = WORD(STATUS);
        if (status & (ERROR | DMA_BOUNDARY))
            return 0;
        if (status & DATA_DONE) {
            WORD(STATUS) = DATA_DONE;
            return wait_idle(host) && HALF(AUTO_CMD_STATUS) == 0;
        }
    }
    return 0;
}

static void require_restored(int restored)
{
    if (!restored) {
        /* An unverified controller must not reach the flash handoff. */
        for (;;)
            __asm__ volatile("wfi");
    }
}

int xpp_fast_sd_read(uint32_t sector, uint32_t count, uint8_t *destination)
{
    uintptr_t host = XPP_ROM_SD_HOST;
    struct saved_host saved;
    int transferred = 0;
    uint32_t argument = sector;
    /* Keep the register base aligned in the generated instructions. */
    __asm__ volatile("" : "+r"(host));
    if (!(*(const volatile uint8_t *)(uintptr_t)XPP_ROM_SD_CARD_FLAGS & 1u)) {
        if (sector > (UINT32_MAX >> 9))
            return 0;
        argument = sector << 9;
    }
    if (WORD(PRESENT) & 3u || WORD(STATUS) != 0 || WORD(SIGNAL_ENABLE) != 0)
        return 0;
    saved = (struct saved_host){
        .dma = WORD(SDMA), .block = WORD(BLOCK), .argument = WORD(ARGUMENT),
        .status_enable = WORD(STATUS_ENABLE), .transfer = HALF(TRANSFER_MODE),
        .host = HALF(HOST_CONTROL), .clock = HALF(CLOCK_CONTROL),
    };
    if (saved.host != ROM_HOST_CONTROL || saved.clock != ROM_CLOCK_CONTROL)
        return 0;

    WORD(STATUS_ENABLE) = saved.status_enable | REQUIRED_STATUS;
    if (switch_speed(host, QUERY_HIGH_SPEED, 1)) {
        int switched = switch_speed(host, SELECT_HIGH_SPEED, 1);
        if (switched) {
            HALF(HOST_CONTROL) = saved.host | HIGH_SPEED_HOST_BIT;
            if (set_clock(host, HIGH_SPEED_CLOCK)) {
                transferred = burst(host, argument, count, destination);
                if (!transferred)
                    require_restored(stop_failed_read(host));
            }
        }
        if (!switched)
            require_restored(reset_lines(host));
        require_restored(set_clock(host, saved.clock));
        /* Even a timed-out SET can have changed the SD card's function. */
        require_restored(switch_speed(host, SELECT_DEFAULT_SPEED, 0));
        HALF(HOST_CONTROL) = saved.host;
    } else {
        require_restored(reset_lines(host));
    }
    WORD(STATUS) = 0xffffffffu;
    WORD(SDMA) = saved.dma;
    WORD(BLOCK) = saved.block;
    WORD(ARGUMENT) = saved.argument;
    HALF(TRANSFER_MODE) = saved.transfer;
    WORD(STATUS_ENABLE) = saved.status_enable;
    __asm__ volatile("dsb sy" ::: "memory");
    return transferred;
}
