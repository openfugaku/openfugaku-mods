#ifndef XP5_MARKER_H
#define XP5_MARKER_H
#include <stdint.h>

/* Binding of the marker build (-DXP5_MARKER, on top of -DXP5_COPY_STUB). Until this build the
 * bytes the stock reset stage copied for section 0 were the flash's own. Here the DRAM copy
 * differs from the flash in a small, named set of 32-bit words (a hook at the section's entry
 * point and a short program in zero padding, marker.S), and the loader is the single authority for
 * that: the card's FFBOOT.BIN is the stock-derived file of the earlier steps (proven equal to the
 * flash word for word), and the loader applies exactly the named words to the DRAM copy itself,
 * after proving
 *   - the flash range has the bound CRC-32 (the stock section), and every named word holds its
 *     bound stock value in the flash;
 *   - the DRAM copy equals the flash in every word before the change;
 *   - applying the named words gives the bound modified CRC-32 (the number the copy stub then
 *     checks at the moment of use, on the DRAM copy and on the destination);
 * and reads the DRAM copy back after the change (every word but the named ones equals the flash,
 * each named word is its bound new value, the CRC-32 is the bound one), taking the words back if
 * it is not. The copy stub falls back to the flash's section on any difference, so the new words
 * only ever reach the stage if the whole section is what the loader bound.
 *
 * Every named word lies below `code_bytes` (the declared size of the section: its code and data).
 * The rest of the copy range is the zero tail that the stage's second core zero-fills in parallel
 * with the copy, and nothing in it may change. The packager fills the inputs; the loader writes the
 * outputs. */
#define MARKER_MAX_WORDS 96
struct setup_sd_marker_word {
    /* Byte offset in the copy range (the section), the stock word (in the flash) and the new word
     * (in the DRAM copy after the change). */
    uint32_t offset, stock, replacement;
};
/* The section's header: its address at +8, its declared size at +0x10 and its entry point at +0x18, which the loader reads
 * from the copy (equal to the flash at that point) and compares with the binding: the address is the copy's, the size is
 * the binding's, and a named word is at the entry point (the hook). */
#define MARKER_HEADER_ADDRESS 0x08
#define MARKER_HEADER_DECLARED 0x10
#define MARKER_HEADER_ENTRY 0x18
/* The marker program's parameter block (marker.S): byte offsets of its 64-bit words, and its size. */
#define MARKER_PARAMS 72
enum {
    MARKER_P_GREEN = 0, MARKER_P_RED = 8, MARKER_P_PIN = 16, MARKER_P_ENABLE = 24, MARKER_P_ENABLE_GREEN = 32,
    MARKER_P_ENABLE_RED = 40, MARKER_P_MUX = 48, MARKER_P_RESTORE = 56, MARKER_P_PHASE = 64,
};
struct setup_sd_marker {
    uint64_t abi;
    /* CRC-32 of the copy range with the named words applied (the copy stub's bound CRC-32). */
    uint64_t modified_crc32;
    /* The section's declared size: every named word and the parameter block lie below it. It has to equal the
     * word at +0x10 of the section's header (-835 otherwise), and one named word is at the header's entry point. */
    uint64_t code_bytes;
    /* The number of named words, in strictly ascending offset order. */
    uint64_t count;
    /* Byte offset in the copy range of the marker program's parameter block (MARKER_PARAMS bytes). The
     * loader reads it from the copy as it will be and refuses the binding unless every word of it is
     * what its own lamp configuration says. */
    uint64_t params_offset;
    struct setup_sd_marker_word words[MARKER_MAX_WORDS];
    /* Outputs: the CRC-32 of the DRAM copy as the loader last measured it (modified, after the change),
     * the number of named words that did not hold their bound value in the flash, the number of
     * other words that differed, and the number of words the loader wrote into the DRAM copy. */
    uint64_t applied_crc32, flash_word_errors, other_word_errors, words_written;
};
/* Added to the REDIRECT_* values of checked_redirect.h and copy_stub.h. */
enum {
    REDIRECT_MARKER_UNPROVEN = 12,  /* a named word is not its bound stock value in the flash, the named words
                                       do not give the bound modified CRC-32, or the program's parameter block is
                                       not what the lamp configuration says (-835, -836) */
    REDIRECT_MARKER_RESTORED = 13,  /* the DRAM copy did not read back as bound after the change: the words were
                                       taken back, RAM 0 was never written (-837) */
};
extern volatile struct setup_sd_marker setup_sd_marker;
#endif
