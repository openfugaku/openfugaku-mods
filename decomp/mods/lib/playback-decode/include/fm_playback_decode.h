#ifndef FM_PLAYBACK_DECODE_H
#define FM_PLAYBACK_DECODE_H

/* 1 when an aligned 16-bit decode of width x height would exceed
 * workspace_bytes, so playback shifts the decode by one half. Widths up to
 * 4896, unaligned sizes and sizes over 16384 keep their full decode. */
unsigned int FM_playback_decode_shift(unsigned int width, unsigned int height,
                                      unsigned int workspace_bytes);

#endif
