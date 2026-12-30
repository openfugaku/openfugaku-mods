#ifndef XP5_EXIF_H
#define XP5_EXIF_H
#include <stdint.h>

/* Binding of the Exif build (-DXP5_EXIF, on top of -DXP5_COPY_STUB): the first build that changes the OS.
 * The stock reset stage loads the OS section (id 6) from the flash through a function that decodes a compressed
 * range with a hardware engine into the section's DRAM address. This build binds the copy stub's call word
 * (setup_sd_redirect.patch_*) to the call of that function, and the stub it writes (exif_stub.S) lets the stage's
 * own function run first, so the engine's decode of this unit's flash is in the destination. The stub then checks
 * each named 32-bit word of that fresh decode against its bound stock value and, only if every one matches, writes
 * the new values with the CPU and reads them back. There is no bulk copy: the card carries no OS bytes.
 *
 * The named words are the bytes of one metadata string of the OS (the Exif Software string's prefix, 16 bytes
 * with its NUL), and nothing else: every word that may differ lies inside `window`, and the table also names
 * check-only words (replacement == stock) that anchor the decode around it. The loader refuses the binding
 * unless the section's row in the flash table (read through the aperture after the table's CRC-32 has
 * passed) says what the binding says, the stage's call passes the bound id, and the table is well formed.
 *
 * Fields as this build reads them: setup_sd_redirect.patch_offset/old/new the call of the load function (stock
 * `bl load`, and a `bl` to the stub), copy_file_offset 0 and copy_bytes/copy_crc32 the small file the loader
 * streams to DRAM (the read-only startup requires one; this build keeps it at 4 KiB), copy_nor the aperture address
 * of the compressed range. The packager fills the inputs; the loader writes the outputs. */
#define EXIF_MAX_WORDS 8
struct setup_sd_exif_word {
    /* The destination address of the word (4-aligned, inside the section's initialized bytes), its value in
     * the hardware decode of the stock flash, and the value it gets (equal to `stock` for a check-only word). */
    uint64_t address;
    uint32_t stock, replacement;
};
struct setup_sd_exif {
    uint64_t abi;
    /* The flash aperture the section table's flash offsets are relative to. */
    uint64_t aperture;
    /* The compressed flash range at setup_sd_redirect.copy_nor: its length and CRC-32. */
    uint64_t comp_bytes, comp_crc32;
    /* The RAM address of the main section table (its first word points at the rows), the section id the stage's
     * call passes (`mov w0, #id` right before the call), the section's destination and its initialized bytes. */
    uint64_t table_ram, section_id, dst, head_bytes;
    /* The one place a word may change: address and length (16: the string and its NUL). */
    uint64_t window_address, window_bytes;
    /* The named words, in strictly ascending address order, and the CRC-32 of the window's bytes before and
     * after the change (assembled by the loader from the table, and bound by the packager's own decode). */
    uint64_t count, stock_crc32, modified_crc32;
    struct setup_sd_exif_word words[EXIF_MAX_WORDS];
    /* Outputs: the CRC-32 the loader measured over the compressed flash range, over the file's DRAM copy, and over
     * the window's stock and modified bytes as the table says; the number of table rows read. */
    uint64_t comp_crc32_measured, copy_crc32_measured, window_crc32_measured[2], rows_read, reserved[3];
};
/* The stub's parameter block (exif_stub.S): byte offsets of its 64-bit words. */
#define EXIF_STUB_PARAMS 296
enum {
    EX_P_SELF = 0, EX_P_RETURN = 8, EX_P_ID = 16, EX_P_FUNC = 24, EX_P_DST = 32, EX_P_BYTES = 40,
    EX_P_GREEN = 48, EX_P_RED = 56, EX_P_PIN = 64, EX_P_PULSE = 72, EX_P_GAP = 80, EX_P_ENABLE = 88,
    EX_P_ENABLE_GREEN = 96, EX_P_ENABLE_RED = 104, EX_P_MUX = 112, EX_P_RESTORE = 120, EX_P_COUNT = 128,
    EX_P_TABLE = 136, /* EXIF_MAX_WORDS entries of 16 bytes: address (64 bits), stock, replacement */
    EX_OUT_STATUS = 264, EX_OUT_BAD = 272, EX_OUT_RESULT = 280, EX_OUT_WRITTEN = 288,
};
/* Added to the REDIRECT_* values of checked_redirect.h and copy_stub.h. */
enum {
    REDIRECT_EXIF_UNPROVEN = 12,   /* the stage's call, the section's row or the named-word table is not what the binding
                                      says (-835, -836) */
};
extern volatile struct setup_sd_exif setup_sd_exif;
#endif
