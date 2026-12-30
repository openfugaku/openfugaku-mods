#ifndef FM_CACHES_LINES_H
#define FM_CACHES_LINES_H
/* EXR II refuses a range off whole 32-byte lines (fm_caches.h): its two
 * Cortex-R4F cores' L1 data caches are not coherent, and maintaining part of
 * a line the other core shares is the X19 lost update (X-E2S, 2026-12-21). */
#define FM_CACHES_PARTIAL_LINES FM_CACHES_PARTIAL_REFUSED
#endif
