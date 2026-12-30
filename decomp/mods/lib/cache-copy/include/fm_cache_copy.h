#ifndef FM_CACHE_COPY_H
#define FM_CACHE_COPY_H

/* Copy `bytes` (a multiple of 4) between word-aligned buffers. On ARM the
 * whole 32-byte prefixes go by ldm/stm with a PLD four lines ahead of the
 * source; the trailing words copy plainly. No cache maintenance: the caller
 * owns the buffers and publishes them. */
void FM_cacheCopyLines(void *destination, const void *source, unsigned int bytes);

#endif
