#ifndef XPP_CONVERSION_CACHE_H
#define XPP_CONVERSION_CACHE_H
/* The bodies whose playback mapping is known, which is what the RAW editor's drafts need: a preview's passes run
 * on a small copy, a saved JPEG takes the editor's size, quality, turn and angle. */
#if defined(XPP_PLAY_CACHED_START) && !defined(XPP_STILL_RAW_EDITOR)
#define XPP_STILL_RAW_EDITOR 1
#endif
/* RAW conversion in PLAY: stock maps its picture memory uncached (targets/xt20-211.h
 * XPP_PLAY_CACHED_START), so the CPU stages (effect passes, mirror, straighten) read every
 * pixel from DRAM. These calls map the whole 1 MiB sections inside a span cached while those
 * stages run and uncached again before stock's engines read it. Only whole sections are
 * switched: no section is split into small pages, and the chain's section check
 * (xpp_still_mapped_rw) keeps holding. A span is switched only when every section of it is
 * mapped Normal uncached now; anything else is left alone (the stages then run as before). */
/* Map cached; returns the number of bytes switched (0 = none), from *first on. */
unsigned int FM_XppConversionCache_on(unsigned int start, unsigned int bytes, unsigned int *first);
/* Back to the PLAY mapping (uncached); memory_attributes_set cleans both cores' caches first. */
void FM_XppConversionCache_off(unsigned int first, unsigned int bytes);
/* A conversion lease whose whole span is sections: 1 MiB aligned, size rounded up to 1 MiB.
 * *rounded gets the reserved size and *epoch (0: not wanted) the pool the lease is from. 0 when the pool has no
 * such extent. */
void *FM_XppConversionCache_reserve(unsigned int bytes, unsigned int *rounded, unsigned int *epoch);
/* A draft's lease also carries the effect arena: while offered, a RAW conversion's arena request of at most
 * `bytes` takes [arena, arena + bytes) instead of a lease of its own (cached_arena.c). Offer 0 to withdraw. */
void FM_XppStillArena_offer(unsigned char *arena, unsigned int bytes);
#endif
