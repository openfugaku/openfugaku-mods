#ifndef FM_WORD_ACCESS_H
#define FM_WORD_ACCESS_H

unsigned int FM_readLe16(const void *bytes);
unsigned int FM_readLe32(const void *bytes);
void FM_writeLe16(void *bytes, unsigned int value);
void FM_writeLe32(void *bytes, unsigned int value);

#endif
