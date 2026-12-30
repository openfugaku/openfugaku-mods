#ifndef XP5_OS_H
#define XP5_OS_H
#include <stdint.h>

/* Binding of the OS build (-DXP5_OS, on top of -DXP5_COPY_STUB). The stock reset stage loads the OS
 * section (id 6) from the flash through a function that decodes a compressed range with a hardware
 * engine into the section's DRAM address. This build binds the copy stub's call word
 * (setup_sd_redirect.patch_*) to the call of that function, and the stub it writes (os_stub.S) runs
 * the stage's own function first and then compares the decode, at that moment, with the DRAM copy
 * the card supplied, word for word, before it writes the copy over the destination.
 *
 * Fields of setup_sd_redirect as this build reads them: patch_offset/old/new the call of the load
 * function (stock `bl load`, and a `bl` to the stub); copy_file_offset and copy_bytes the DRAM copy in
 * the file (the whole file: offset 0, the length of the file), copy_crc32 its CRC-32 (the file's),
 * copy_nor the flash-aperture address of the compressed range (whose length and CRC-32 are below).
 * The packager fills the inputs; the loader writes the last four words. */
struct setup_sd_os {
    uint64_t abi;
    /* The compressed flash range at setup_sd_redirect.copy_nor: its length and CRC-32. */
    uint64_t comp_bytes, comp_crc32;
    /* The section id the stub is bound to (the call's argument), the destination of the decode, the
     * stage's copy function (RAM-0 address) and the bytes per call of it. */
    uint64_t section_id, dst, copy_fn, chunk, reserved_in;
    /* Outputs: the CRC-32 the loader measured over the compressed flash range, and over the DRAM copy. */
    uint64_t comp_crc32_measured, copy_crc32_measured, reserved_out[2];
};
/* The stub's parameter block (os_stub.S): byte offsets of its 64-bit words. */
#define OS_STUB_PARAMS 184
enum {
    OS_P_SELF = 0, OS_P_RETURN = 8, OS_P_ID = 16, OS_P_FUNC = 24, OS_P_DST = 32, OS_P_BYTES = 40, OS_P_DRAM = 48,
    OS_P_COPY = 56, OS_P_CHUNK = 64, OS_P_GREEN = 72, OS_P_RED = 80, OS_P_PIN = 88, OS_P_PULSE = 96, OS_P_GAP = 104,
    OS_P_ENABLE = 112, OS_P_ENABLE_GREEN = 120, OS_P_ENABLE_RED = 128, OS_P_MUX = 136, OS_P_RESTORE = 144,
    OS_OUT_STATUS = 152, OS_OUT_DIFF1 = 160, OS_OUT_DIFF2 = 168, OS_OUT_RESULT = 176,
};
extern volatile struct setup_sd_os setup_sd_os;
#endif
