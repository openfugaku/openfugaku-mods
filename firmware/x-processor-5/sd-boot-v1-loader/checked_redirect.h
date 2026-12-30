#ifndef XP5_CHECKED_REDIRECT_H
#define XP5_CHECKED_REDIRECT_H
#include <stdint.h>

/* Binding of the checked-redirect build (-DXP5_CHECKED_REDIRECT, on top of -DXP5_READ_ONLY_STARTUP).
 * After the read-only startup has streamed FFBOOT.BIN into spare DRAM and checked it, the loader
 * proves that one range of that copy is byte for byte what the installed flash holds (and that the
 * flash and the stock reset image are the ones the packager measured), and only then, with
 * `apply`, changes ONE 32-bit word of the stock reset image in RAM 0 so that the stock reset stage
 * copies that range from the DRAM copy instead of from the flash. The bytes the stock stage then
 * copies are the flash's own, so the boot is the stock boot; a redirect that is not proven is never
 * made and the stock boot goes on from the flash untouched. The packager fills the inputs; the
 * loader writes the last four words. */
struct setup_sd_redirect {
    uint64_t abi;
    /* 0: verify only (RAM 0 is not written). 1: also make the one-word change. */
    uint64_t apply;
    /* The RAM-0 word that is changed: byte offset (4-aligned, inside the guard's extent, not the
     * selector word) and its stock and new 32-bit values. */
    uint64_t patch_offset, patch_old, patch_new;
    /* CRC-32 of RAM [0, guard_bytes) as the stock initializer leaves it, and as it must be after
     * the one-word change (the packager measured both on the stock reset image). */
    uint64_t ram0_stock_crc32, ram0_patched_crc32;
    /* The range: its offset in FFBOOT.BIN (the file is a RAM image, so this is also the address
     * it is loaded at), its length (a multiple of 4), the flash-aperture address of the bytes it
     * must equal and the CRC-32 of those bytes (packager-measured in the update). */
    uint64_t copy_file_offset, copy_bytes, copy_nor, copy_crc32;
    /* The two section tables the stock stage may read (main and alternate) in the flash
     * aperture, their common length and their CRC-32s: they say which range the stage copies. */
    uint64_t table_bytes, table_nor[2], table_crc32[2];
    /* Outputs: one of the REDIRECT_* values, the CRC-32 the loader measured over the flash
     * range, the CRC-32 of RAM [0, guard_bytes) at the end, and the bytes compared. */
    uint64_t status, nor_crc32, ram0_crc32_final, compared_bytes;
};
enum {
    REDIRECT_UNSET = 0,
    REDIRECT_VERIFIED = 1,         /* proven, RAM 0 not written (apply 0) */
    REDIRECT_ARMED = 2,            /* proven, the word changed and read back */
    REDIRECT_TABLE_DIFFERS = 3,    /* a section table in the flash is not the bound one */
    REDIRECT_NOR_DIFFERS = 4,      /* the flash range is not the bound one */
    REDIRECT_COPY_DIFFERS = 5,     /* the DRAM copy differs from the flash range */
    REDIRECT_RAM0_UNEXPECTED = 6,  /* RAM 0 is not the stock image the packager measured */
    REDIRECT_RESTORED = 7,         /* the change did not verify and was taken back (verified) */
    REDIRECT_STUCK = 8,            /* the change did not verify and could not be taken back: halt */
    REDIRECT_COPY_CHANGED = 9,     /* armed, then the DRAM copy or RAM 0 changed before the hand-off:
                                      taken back, stock boot (-841) */
    REDIRECT_RAM0_CHANGED = 10,    /* verify-only, and RAM 0 is not the stock image at the end: halt (-902) */
};
/* The redirect word has to be `orr x0, x20, #destination` (64-bit element, N = 1, one run of
 * ones): every bit but the immediate is fixed, and the immediate has to decode to the bound
 * destination. No dependency but <stdint.h>, so a host program can test it. */
static inline int redirect_word_is_orr_of(uint32_t word, uint64_t destination)
{
    if ((word & 0xffc003ffu) != 0xb2400280u) return 0;
    unsigned immr = (word >> 16) & 63, imms = (word >> 10) & 63;
    if (imms == 63) return 0;
    uint64_t ones = (UINT64_C(1) << (imms + 1)) - 1;
    uint64_t value = immr ? (ones >> immr) | (ones << (64 - immr)) : ones;
    return value == destination;
}
extern volatile struct setup_sd_redirect setup_sd_redirect;
#endif
