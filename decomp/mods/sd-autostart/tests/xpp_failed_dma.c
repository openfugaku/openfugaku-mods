#include <assert.h>
#include <stdint.h>
#include "sd_autostart.h"

volatile unsigned int nor_flash_ready = 0x77666555u;
volatile unsigned int nor_flash_sector_size = 0x1000;
static unsigned char *held;

int flash_read_wait(void *destination, unsigned int address,
                    unsigned int bytes, unsigned int mode)
{
    assert(!held && address == 0xf0000000u && bytes == 0x1000 && mode == 0);
    assert((uintptr_t)destination % 64u == 0);
    held = destination;
    /* Distinguish a retained DMA destination from one cleared for reuse. */
    held[0] = 0x31;
    return -5;
}

int nor_flash_write(unsigned int address, const void *source,
                    unsigned int bytes, int mode)
{
    (void)address;
    (void)source;
    (void)bytes;
    (void)mode;
    assert(0 && "Must never write after a failed DMA read");
    return -5;
}

int main(void)
{
    const struct SdAutostart_Image image = {
        .blockBytes = 0x20000, .redirectOffset = 0x2c, .subsectorBytes = 0x1000,
    };
    int before, after;
    assert(SdAutostart_apply(&image, 1, &before, &after) == SdAutostart_Error_READ);
    assert(before == SdAutostart_State_UNKNOWN && after == SdAutostart_State_UNKNOWN);
    assert(!SdAutostart_settled(&image, 1, &before));
    assert(SdAutostart_apply(&image, 0, &before, &after) == SdAutostart_Error_READ);
    assert(held && held[0] == 0x31);
    return 0;
}
