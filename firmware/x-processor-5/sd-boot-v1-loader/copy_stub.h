#ifndef XP5_COPY_STUB_H
#define XP5_COPY_STUB_H
#include <stdint.h>

/* Binding of the copy-stub build (-DXP5_COPY_STUB, on top of -DXP5_CHECKED_REDIRECT). Where the
 * checked redirect changes the section load's source, this build changes the stage's copy call
 * (setup_sd_redirect.patch_*: the stock `bl copy` and a `bl` to the stub) and writes a stub into
 * dead nop padding of the stock reset image first. The stub (copy_stub.S, as the packager fills
 * its parameter block) checks the DRAM copy at the moment of use, copies from it, checks the
 * destination, and falls back to the flash copy on any difference.
 *
 * The loader proves, before it writes anything, that the stub region holds only the stock filler
 * word and that the stub bytes it was given have the bound CRC-32; it writes the stub before the
 * call word (so the stub is dead code until the call word goes in), reads both back (CRC-32 of the
 * region, then of the whole RAM-0 image against the packager's patched image), and takes both back
 * if anything differs. The packager fills the inputs; the loader writes the last words. */
/* The hook build's stub carries a table of sixteen named words and is larger; every other build keeps 1024. */
#ifdef XP5_HOOK
#define COPY_STUB_MAX 1280
#else
#define COPY_STUB_MAX 1024
#endif
struct setup_sd_copy_stub {
    uint64_t abi;
    /* RAM-0 byte offset of the stub (4-aligned, inside the guard, away from the selector word and
     * the call word) and its length (a multiple of 4, at most COPY_STUB_MAX); the first byte is
     * its entry. */
    uint64_t stub_offset, stub_bytes;
    /* The word the region holds in the stock reset image (a nop), and the CRC-32 of the stub bytes
     * as the packager built them (the bytes the region must hold after the write). */
    uint64_t stock_word, stub_crc32;
    /* Where the stub's parameter block (COPY_STUB_PARAMS bytes of 64-bit words, the offsets below)
     * lies inside the image. The loader refuses the binding (-834) unless every word of it is what the
     * rest of the binding and the loader's own lamp configuration say it has to be. */
    uint64_t params_offset;
    uint8_t image[COPY_STUB_MAX];
    /* Outputs: the CRC-32 the loader measured over the region after writing it. */
    uint64_t region_crc32, reserved[3];
};
/* The stub's parameter block (copy_stub.S): byte offsets of its 64-bit words. */
#define COPY_STUB_PARAMS 176
enum {
    STUB_P_SELF = 0, STUB_P_DST = 8, STUB_P_FLASH = 16, STUB_P_BYTES = 24, STUB_P_DRAM = 32, STUB_P_CRC = 40,
    STUB_P_COPY = 48, STUB_P_GREEN = 56, STUB_P_RED = 64, STUB_P_PIN = 72, STUB_P_PULSE = 80, STUB_P_GAP = 88,
    STUB_P_ENABLE = 96, STUB_P_ENABLE_GREEN = 104, STUB_P_ENABLE_RED = 112, STUB_P_MUX = 120, STUB_P_RETURN = 128,
    STUB_P_RESTORE = 136, STUB_OUT_STATUS = 144, STUB_OUT_SRC_CRC = 152, STUB_OUT_DST_CRC = 160, STUB_OUT_RESULT = 168,
};
/* Added to the REDIRECT_* values of checked_redirect.h. */
enum {
    REDIRECT_STUB_UNEXPECTED = 11, /* the region is not the stock filler, the bytes differ from the bound CRC-32, or
                                      a word of the stub's parameter block is not what the binding says */
};
/* The word is `bl target` when placed at `at`. No dependency but <stdint.h>, so a host program can
 * test it. */
static inline int redirect_word_is_bl_to(uint32_t word, uint64_t at, uint64_t target)
{
    if ((word & 0xfc000000u) != 0x94000000u) return 0;
    int64_t offset = (int64_t)(word & 0x3ffffffu);
    if (offset & 0x2000000) offset -= 0x4000000;
    return (int64_t)at + offset * 4 == (int64_t)target;
}
/* The target of the bl word `word` placed at `at` (the caller has checked that it is a bl). */
static inline int64_t redirect_bl_target(uint32_t word, uint64_t at)
{
    int64_t offset = (int64_t)(word & 0x3ffffffu);
    if (offset & 0x2000000) offset -= 0x4000000;
    return (int64_t)at + offset * 4;
}
extern volatile struct setup_sd_copy_stub setup_sd_copy_stub;
#endif
