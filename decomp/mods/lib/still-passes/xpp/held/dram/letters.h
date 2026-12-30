#ifndef FM_STILL_LETTERS_H
#define FM_STILL_LETTERS_H

/* The edge print's letters, packed whole. A code byte below 0x80 precedes that
 * many literals plus one; 0x80 | n stands for n + 1 zeros, 0xc0 | n for n + 1
 * bytes of 255. */
#define FM_STILL_LETTERS_BYTES 29248u
extern const unsigned char FM_StillLetters_cols[49];
extern const unsigned short FM_StillLetters_offsets[49];
extern const unsigned char FM_StillLetters_packed[];

#endif
