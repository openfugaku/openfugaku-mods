#ifndef XP5_SPEED_H
#define XP5_SPEED_H
#include <stdint.h>
#include "sd_pio.h"

/* Boot-speed options of the speed build (-DXP5_SPEED), ported from the X-M5 1.30 SD boot.
 * The packager leaves this block as built, so a card built
 * without the options boots exactly as the default loader does; a post-processor
 * (tools/sd-card-loaders/xp5_speed_card.py) sets the flags and packs ffboot.bin.
 *
 *   SPEED_LZ4   ffboot.bin is {'FCZ1', count, packed[count]} + one raw LZ4 block per data run
 *               of the RAM prefix (the runs between the request's zero runs, in order; count =
 *               zero_runs + 1, an empty run has packed size 0). The loader reads the file into
 *               DRAM at SPEED_STAGE, unpacks it with the MMU and D-cache on (EL3; byte copies with
 *               the MMU off otherwise), fills the zero runs, and checks the request CRC over the
 *               unpacked prefix. Needs a startup without the RAM-0 gate (no card-resident setup).
 *   SPEED_HS    CMD6 high-speed mode and half the bound transfer divider, checked by re-reading a
 *               sector; any failure switches back to the bound default-speed clock.
 *   SPEED_SDMA  SDMA reads into the DRAM stage after a one-sector PIO-versus-SDMA self-test; PIO
 *               for the rest of the boot on any failure. Only with SPEED_LZ4 (the final CRC is
 *               taken after every DMA write has landed).
 */
#define SPEED_MAGIC UINT64_C(0x3130445053324858) /* "XH2SPD01" */
#define SPEED_LZ4 1u
#define SPEED_HS 2u
#define SPEED_SDMA 4u
#define SPEED_FLAGS (SPEED_LZ4 | SPEED_HS | SPEED_SDMA)
#define SPEED_LZ4_MAGIC 0x315a4346u /* 'FCZ1' */
/* Spare DRAM, inside the window fujimod's read-only startup already fills on XP5
 * (0x24459000..0x3e408000) and far above the X-H2 RAM prefix (0..0x5ead000). Both are dead
 * once the loader hands over. */
#define SPEED_TABLES 0x2fff0000u /* L1, L2 (top GiB), two L3: 16 KiB */
#define SPEED_STAGE 0x30000000u
#define SPEED_STAGE_MAX 0x0e000000u

struct setup_sd_speed {
    uint64_t magic, abi, flags, packed_bytes;
    /* Loader results (SRAM, for an emulator or a dump):
     * 0 HS: 0 not asked, 1 on, 0x100 | step << 4 | ... fell back (see speed_loader.inc)
     * 1 SDMA: 0 not asked, 2 verified, 3 failed | why << 8
     * 2 SDMA error status, 4 clock control after the HS step; 3, 5-7 reserved. */
    uint64_t result[8];
};
_Static_assert(sizeof(struct setup_sd_speed) == 96, "speed ABI");
extern volatile struct setup_sd_speed setup_sd_speed;
#endif
