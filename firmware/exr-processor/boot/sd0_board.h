/* EXR II SD0 board routing after ROM NAND initialization. */
#ifndef FM_SD0_BOARD_H
#define FM_SD0_BOARD_H

static inline void fm_sd0_board_select(void)
{
    volatile unsigned int *selection = (volatile unsigned int *)0xfff88028u;
    volatile unsigned int *gates = (volatile unsigned int *)0xfff88030u;

    /* ROM SD0 selects 8 in bits 19:16. Preserve NAND and other fields. */
    *selection = (*selection & ~0x000f0000u) | 0x00080000u;
    /* Clock enables are independent: leave the NAND gate enabled. */
    *gates |= 0x00000200u;
    __asm__ volatile ("dsb" ::: "memory");
}

/* Stock sdhc_configure_clock mode 5 (0x9b031c..0x9b0348): parent
 * field 6 in 0xfff88028 bits 19:16, SDHCI divider 0 (full base clock).
 * The ROM's field 8 with divider 0x0500 is the fallback. Leave the
 * cfgdata-dependent pad timing at 0xfff8941c unchanged. */
#define FM_SD0_HIGH_SPEED_CLOCK 0x0000u

static inline void fm_sd0_parent_clock(void *context, int fast)
{
    volatile unsigned int *selection = (volatile unsigned int *)0xfff88028u;
    (void)context;
    *selection = (*selection & ~0x000f0000u) | (fast ? 0x00060000u : 0x00080000u);
    __asm__ volatile ("dsb" ::: "memory");
}
#endif
