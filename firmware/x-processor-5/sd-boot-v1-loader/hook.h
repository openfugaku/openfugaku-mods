#ifndef XP5_HOOK_H
#define XP5_HOOK_H
#include <stdint.h>

/* Binding of the hook build (-DXP5_HOOK, on top of -DXP5_COPY_STUB): the first build that puts code of ours into
 * the OS. It is the Exif build's route (the stock reset stage loads the OS section, id 6, through a function that
 * decodes the compressed range with a hardware engine; a stub of ours, bound to that call, lets the decode finish,
 * checks every named 32-bit word of the fresh decode against its bound stock value and only then writes the new
 * values with the CPU and reads them back) with a different set of words.
 *
 * Thirteen words, and no others, change. They are:
 *   - the first word of one OS function (`hook_address`, the function that copies the Exif identity record into
 *     the OS's global, stock `stp x29, x30, [sp, #-16]!`), which becomes `b` to the program below;
 *   - twelve words of alignment padding in the OS's code (`cave_address`, stock zero or nop, never executed): four
 *     words of data (the eight bytes of text to look for and the eight bytes of text to write) and eight
 *     instructions, entered at `cave_address + 16`:
 *         ldr x16, [x0, #48]        the first eight bytes of the record's Software text
 *         ldr x17, <old text>
 *         cmp x16, x17
 *         b.ne 1f                   not the stock text: nothing is written
 *         ldr x17, <new text>
 *         str x17, [x0, #48]
 *       1: stp x29, x30, [sp, #-16]!      the instruction the hook displaced
 *         b hook_address + 4
 *
 * The loader assembles those thirteen stock and thirteen new words itself from `hook_address`, `cave_address` and
 * the eight new bytes of text, and refuses any table that is not exactly that (one instruction wrong, one word
 * moved, a stock word that is not zero or a nop, an unprintable character), so the packager's table is only ever
 * the one program the loader knows. The CRC-32 of the stock words and of the new words are bound as well. As in
 * the Exif build, the loader proves the compressed flash range, the section's row in the flash table and the
 * stage's call; the stub proves each stock word against the decode at the moment of use.
 *
 * Fields as this build reads them: setup_sd_redirect.patch_offset/old/new the call of the load function (stock
 * `bl load`, and a `bl` to the stub), copy_file_offset 0 and copy_bytes/copy_crc32 the small file the loader
 * streams to DRAM (the read-only startup requires one; this build keeps it at 4 KiB), copy_nor the aperture address
 * of the compressed range. The packager fills the inputs; the loader writes the outputs. */
#define HOOK_MAX_WORDS 16
/* One hook word and twelve cave words. */
#define HOOK_WORDS 13
#define HOOK_CAVE_WORDS 12
/* The displaced instruction (`stp x29, x30, [sp, #-16]!`) and the stock text the program looks for. */
#define HOOK_DISPLACED 0xa9bf7bfdu
#define HOOK_OLD_TEXT UINT64_C(0x206c617469676944) /* "Digital " */
struct setup_sd_hook_word {
    /* The destination address of the word (4-aligned, inside the section's initialized bytes), its value in
     * the hardware decode of the stock flash, and the value it gets. */
    uint64_t address;
    uint32_t stock, replacement;
};
struct setup_sd_hook {
    uint64_t abi;
    /* The flash aperture the section table's flash offsets are relative to. */
    uint64_t aperture;
    /* The compressed flash range at setup_sd_redirect.copy_nor: its length and CRC-32. */
    uint64_t comp_bytes, comp_crc32;
    /* The RAM address of the main section table (its first word points at the rows), the section id the stage's
     * call passes (`mov w0, #id` right before the call), the section's destination and its initialized bytes. */
    uint64_t table_ram, section_id, dst, head_bytes;
    /* The function whose first word is replaced, and the first word of the twelve-word program (8-aligned). */
    uint64_t hook_address, cave_address;
    /* The number of named words (HOOK_WORDS) and the CRC-32 of their stock words and of their new words, each
     * taken over the words in table order as little-endian bytes (bound by the packager's own decode). */
    uint64_t count, stock_crc32, modified_crc32;
    struct setup_sd_hook_word words[HOOK_MAX_WORDS];
    /* Outputs: the CRC-32 the loader measured over the compressed flash range, over the file's DRAM copy, and over
     * the table's stock and new words; the number of table rows read. */
    uint64_t comp_crc32_measured, copy_crc32_measured, words_crc32_measured[2], rows_read, reserved[3];
};
/* The stub's parameter block (hook_stub.S): byte offsets of its 64-bit words. */
#define HOOK_STUB_PARAMS 424
enum {
    HK_P_SELF = 0, HK_P_RETURN = 8, HK_P_ID = 16, HK_P_FUNC = 24, HK_P_DST = 32, HK_P_BYTES = 40,
    HK_P_GREEN = 48, HK_P_RED = 56, HK_P_PIN = 64, HK_P_PULSE = 72, HK_P_GAP = 80, HK_P_ENABLE = 88,
    HK_P_ENABLE_GREEN = 96, HK_P_ENABLE_RED = 104, HK_P_MUX = 112, HK_P_RESTORE = 120, HK_P_COUNT = 128,
    HK_P_TABLE = 136, /* HOOK_MAX_WORDS entries of 16 bytes: address (64 bits), stock, replacement */
    HK_OUT_STATUS = 392, HK_OUT_BAD = 400, HK_OUT_RESULT = 408, HK_OUT_WRITTEN = 416,
};
/* Added to the REDIRECT_* values of checked_redirect.h and copy_stub.h. */
enum {
    REDIRECT_HOOK_UNPROVEN = 12,   /* the stage's call, the section's row or the named-word table is not what the binding
                                      says (-835, -836) */
};
extern volatile struct setup_sd_hook setup_sd_hook;
#endif
