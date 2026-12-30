/* One uncached diagnostic word survives the X70 stock fallback. */
#ifndef FM_SD_PROGRESS_H
#define FM_SD_PROGRESS_H

/* The low 16 bits are SDHCI error status; bits 16 and 17 record command
 * complete and the normal-status error summary. Command 63 means no command
 * was issued or that the ROM did not expose one. During stage-2 initialization,
 * step 0 records a command before issue; step 15 records a wait. In step 15,
 * command slots 56..61 mean reset, inhibit, internal clock stable, card clock
 * ready, ACMD41 retry, and configure, respectively. The low halfword is the
 * sampled wait register (or ACMD41 OCR high halfword), and remains SDHCI error status for
 * ordinary command numbers. The adjacent sample word retains the complete
 * register value, including the upper bits of the 32-bit present-state read. */
#define FM_SD_PROGRESS_ADDRESS 0x5d01ff40u
#define FM_SD_PROGRESS_SAMPLE_ADDRESS 0x5d01ff44u
#define FM_SD_PROGRESS_MAGIC 0xd0000000u
#define FM_SD_PROGRESS_NO_COMMAND 63u

enum fm_sd_progress_step {
    FM_SD_PROGRESS_STAGE1 = 1,
    FM_SD_PROGRESS_NAND_HEADER = 2,
    FM_SD_PROGRESS_NAND_LOAD = 3,
    FM_SD_PROGRESS_ROM_MOUNT = 4,
    FM_SD_PROGRESS_ROM_OPEN = 5,
    FM_SD_PROGRESS_ROM_READ = 6,
    FM_SD_PROGRESS_STAGE2_LOAD = 7,
    FM_SD_PROGRESS_STAGE2 = 8,
    FM_SD_PROGRESS_IDENTITY = 9,
    FM_SD_PROGRESS_SD_INIT = 10,
    FM_SD_PROGRESS_FAT_MOUNT = 11,
    FM_SD_PROGRESS_BOOT_PLAN = 12,
    FM_SD_PROGRESS_STAGE3_LOAD = 13,
    FM_SD_PROGRESS_STAGE3 = 14,
    FM_SD_PROGRESS_SD_WAIT = 15,
    FM_SD_PROGRESS_SD_ISSUE = 0,
};

static inline void fm_sd_progress(unsigned int step, unsigned int command,
                                  unsigned int normal, unsigned int error)
{
    *(volatile unsigned int *)FM_SD_PROGRESS_ADDRESS =
        FM_SD_PROGRESS_MAGIC | ((step & 15u) << 24) | ((command & 63u) << 18)
        | ((normal & 1u) << 16) | ((normal & 0x8000u) << 2) | (error & 0xffffu);
    __asm__ volatile ("dsb" ::: "memory");
}

#ifdef FM_SD_H
/* Shared with the isolated driver-harness fault fixture. */
static void fm_sd_progress_driver(void *context, enum FM_SDHost_progress_point point,
                                  uint8_t command, uint16_t normal, uint32_t value)
{
    unsigned int step = FM_SD_PROGRESS_SD_WAIT;
    (void)context;
    if (point == FM_SD_PROGRESS_COMMAND_ISSUE)
        step = FM_SD_PROGRESS_SD_ISSUE;
    else if (point >= FM_SD_PROGRESS_RESET && point <= FM_SD_PROGRESS_ACMD41_RETRY)
        command = 56u + (unsigned int)point - FM_SD_PROGRESS_RESET;
    *(volatile uint32_t *)FM_SD_PROGRESS_SAMPLE_ADDRESS = value;
    fm_sd_progress(step, command, normal, value);
}
#endif

static inline void fm_sd_progress_rom(unsigned int step)
{
    volatile unsigned short *host = (volatile unsigned short *)0xfff50000u;
    unsigned int command = host[0x0eu / 2] >> 8;
    fm_sd_progress(step, command, host[0x30u / 2], host[0x32u / 2]);
}
#endif
