#ifndef FM_MAKER_NOTE_H
#define FM_MAKER_NOTE_H

/* Set one LONG tag in a serialized FujiFilm MakerNote of `size` bytes, in a
 * buffer with room for 12 more. An entry already there takes the value;
 * otherwise one is inserted in tag order and the indirect offsets after it
 * move. Returns the new size. A note it cannot read stays as it is. */
unsigned int FM_MakerNote_setLong(unsigned char *note, unsigned int size, unsigned int tag, unsigned int value);

#endif
