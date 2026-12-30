#ifndef XP5_READ_ONLY_H
#define XP5_READ_ONLY_H
#include <stdint.h>

/* Binding of the read-only startup build (-DXP5_READ_ONLY_STARTUP). The loader reads the whole
 * of FFBOOT.BIN from the card into DRAM, checks its length and CRC-32, reads the DRAM back and
 * checks it again, and nothing more: it writes no RAM 0, gates and holds nothing, and executes
 * nothing it read. The stock bootstrap then continues from the installed flash exactly as on a
 * normal start. The packager fills the inputs; the loader writes the last five words. */
struct setup_sd_read_only {
    uint64_t abi;
    /* DRAM address at which the file is streamed (4 KiB aligned). The loader refuses a bound
     * that does not lie wholly inside [READ_ONLY_FLOOR, READ_ONLY_CEILING) for the request's
     * length. */
    uint64_t destination;
    /* RAM-0 guard: the loader takes the CRC-32 of RAM [0, guard_bytes) and the 64-bit word at
     * selector_offset after the stock initializer has run, and again after the stream; any
     * difference halts it (-900, alternating red and green on the lamp) before the stock boot is
     * handed anything. guard_bytes is the stock reset image's size (a multiple of 4);
     * selector_offset is 4-aligned with the word inside it. */
    uint64_t guard_bytes, selector_offset;
    /* Outputs. The guard's CRC and selector, before and after; the CRC-32 of the DRAM target read
     * back after the stream. */
    uint64_t ram0_crc32_before, ram0_crc32_after, selector_before, selector_after;
    uint64_t readback_crc32;
};
/* DRAM the loader may fill: the gap that a boot of the X100VI 1.31 firmware to its shooting
 * screen never touches, found in the emulator, 0x24459000 to 0x3e408000.
 * Below it the stock firmware keeps its live-view
 * and image buffers (the X-T5's 0x20000000 is among them); above it, memory it uses later. The
 * packager enforces the same two numbers. */
#define READ_ONLY_FLOOR UINT64_C(0x24459000)
#define READ_ONLY_CEILING UINT64_C(0x3e408000)
extern volatile struct setup_sd_read_only setup_sd_read_only;
#endif
