#include <assert.h>
#include <string.h>
#include "fm_sd_protocol.h"
#include "fm_fat_name.h"

typedef struct {
    unsigned int step, fail;
    uint32_t ocr;
} Reader;

static int exchange(void *context, uint32_t request, uint32_t argument, uint32_t *response)
{
    Reader *r = context;
    static const unsigned int expected[][2] = {
        {0, 0}, {8, 0x1aa}, {55, 0}, {41, 0x40ff8000},
        {2, 0}, {3, 0}, {7, 0x12340000}, {55, 0x12340000}, {6, 2}, {16, 512}
    };
    unsigned int step = r->step++;
    if (step > 3 && !r->ocr) step = 2 + step % 2;
    assert(step < 10);
    assert(request >> 24 == expected[step][0]);
    assert(argument == expected[step][1]);
    if (step == r->fail) return -42;
    if (response)
        *response = step == 1 ? 0x1aa : step == 3 ? r->ocr : 0x12340000;
    return 0;
}

int main(void)
{
    uint16_t csd[8] = {0};
    assert(!FM_SDProtocol_sectors(csd));
    csd[7] = 0x40;
    assert(FM_SDProtocol_sectors(csd) == 1024);
    csd[2] = 0xff00;
    csd[3] = 0x3fff;
    assert(!FM_SDProtocol_sectors(csd));
    assert(FM_SDProtocol_chunk(0) == 1024);
    assert(FM_SDProtocol_chunk(512 * 1023) == 1);
    assert(FM_SDProtocol_chunk(512 * 1024) == 1024);
    assert(!FM_SDProtocol_retrySlow(-6, -6, 1));
    assert(!FM_SDProtocol_retrySlow(-4, -6, 0));
    assert(FM_SDProtocol_retrySlow(-4, -6, 1));
    assert(FM_SD_TRANSFER_STATE(4u << 9));
    assert(!FM_SD_TRANSFER_STATE(3u << 9));
    char path[13];
    FM_FatName_path("BATTERY REG", path);
    assert(!strcmp(path, "BATTERY.REG"));
    FM_FatName_path("12345678BIN", path);
    assert(!strcmp(path, "12345678.BIN"));
    for (unsigned int fail = 0; fail <= 10; ++fail) {
        Reader r = {0, fail, 0xc0000000u};
        int result = FM_SDProtocol_powerUp(exchange, &r, -95, -110);
        if (!result) result = FM_SDProtocol_selectForRead(exchange, &r);
        assert(result == (fail < 10 ? -42 : 0));
        assert(r.step == (fail < 10 ? fail + 1 : 10));
    }
    Reader busy = {0, 10, 0};
    assert(FM_SDProtocol_powerUp(exchange, &busy, -95, -110) == -110);
    assert(busy.step == 602);
    Reader standard = {0, 10, 0x80000000u};
    assert(FM_SDProtocol_powerUp(exchange, &standard, -95, -110) == -95);
    return 0;
}
