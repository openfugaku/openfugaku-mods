/* Button SD boot: recover stock stage 1 using only ROM and NAND header facts. */
#include "rom_nand.h"
#include "sd_progress.h"
extern unsigned int sd_boot_v2_autostart_main(void);

unsigned int fm_sd_boot_v2_main(void)
{
    unsigned int header[256];
    unsigned int chip = fm_nand_chip(), block, good = 0, page;
    fm_sd_progress(FM_SD_PROGRESS_STAGE1, FM_SD_PROGRESS_NO_COMMAND, 0, 0);
    FM_REG(FM_ROM_POWER_HOLD) |= FM_ROM_POWER_MASK;
    if (chip > 3)
        return ~0u;
    fm_nand_initialize(chip);
    fm_sd_progress(FM_SD_PROGRESS_NAND_HEADER, FM_SD_PROGRESS_NO_COMMAND, 0, 0);
    for (block = 0; block < 0x800 && good < 2; ++block) {
        if (fm_nand_probe(chip, block) != 0)
            continue;
        ++good;
        for (page = 0; page < 6; page += 2) {
            if (fm_nand_sector(chip, header, block, page) != 0
                || fm_nand_sector(chip, header + 128, block, page + 1) != 0)
                continue;
            if (header[0] == 0x00ffaa55u && header[1] == 0x01234567u
                && header[2] == 0x89abcdefu) {
                unsigned int count = header[6] & 0x3ffffu;
                /* Do not let a damaged header overwrite the stage-2 area. */
                if (!count || count > (0x100000u >> fm_nand_block_shift(chip)))
                    return ~0u;
                fm_sd_progress(FM_SD_PROGRESS_NAND_LOAD, FM_SD_PROGRESS_NO_COMMAND, 0, 0);
                if (((int (*)(unsigned int, unsigned int, unsigned int, unsigned int))
                     FM_ROM_NAND_LOAD)(chip, 0x40000000u, count,
                                      (header[4] >> 8) & 7u) != 0)
                    return ~0u;
                return sd_boot_v2_autostart_main();
            }
        }
    }
    return ~0u;
}
