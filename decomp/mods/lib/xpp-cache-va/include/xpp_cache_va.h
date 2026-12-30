#ifndef XPP_CACHE_VA_H
#define XPP_CACHE_VA_H

/* Data-cache maintenance of the calling core by virtual address to the point of coherency, for
 * the X-Processor 4 (X-T3). The line size is read from CTR. Every call is one operation per line
 * and ends with DSB; there is never a whole-cache walk, so it is safe on the UI task (the stock
 * set/way routine migrates the calling thread across both cores). Zero bytes is a no-op. */

/* DCCMVAC over the range: a CPU producer before a device reads it. */
void xpp_cache_clean_va(const void *storage, unsigned int bytes);

/* DCIMVAC over the whole lines inside the range: a CPU consumer before it reads what a device
 * wrote. A partial first or last line may hold a neighbor's dirty data, so it is cleaned and
 * invalidated (DCCIMVAC) instead, never discarded. */
void xpp_cache_invalidate_va(const void *storage, unsigned int bytes);

#endif
