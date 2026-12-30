/* X-Processor Pro bodies record 4K. */
#ifndef FM_MOVIE_ENCODER_STREAMS_H
#define FM_MOVIE_ENCODER_STREAMS_H

#define FM_MOVIE_ENCODER_4K 1
/* Largest 1920x1080 rate, in kbit/s: the last whose rate / 8 + 1 fits the
 * codec's 15-bit field. */
#define FM_MOVIE_ENCODER_FHD_MAX_KBPS (0x7ffe << 3)

#endif
