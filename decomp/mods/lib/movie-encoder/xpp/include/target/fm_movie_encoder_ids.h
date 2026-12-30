/* Config-store ids of the movie encoder table (X-Processor Pro, located on
 * X-T20 2.11 at 0x1a2842c: 25 rows of 0x38 bytes, rate id at +0xc,
 * clip-limit ids at +0x10/+0x14). Rate ids step by 3 (one u24 each):
 *   UHD (4K 29.97/25/24/23.98)        0x8eb7, 0x8eba, 0x8ebd   99328 kbit/s
 *   FULL HD (59.94/50/29.97/25/24/23.98) 0x8ec0 .. 0x8ecc        35758 kbit/s
 * 720p (0x8ecf..), VGA and high-speed rows (0x8ee4..) keep their rates. */
#ifndef FM_MOVIE_ENCODER_IDS_H
#define FM_MOVIE_ENCODER_IDS_H

#define FM_MOVIE_ENCODER_RATE_ID_STEP 3u
static const unsigned short FM_MovieEncoder_rateIds[2][2] = {
    {0x8ec0u, 0x8eccu}, /* FM_MovieEncoder_FULL_HD: first, last */
    {0x8eb7u, 0x8ebdu}, /* FM_MovieEncoder_UHD */
};

#endif
