#ifndef FM_FOCAL_HOST_COMPILE_H
#define FM_FOCAL_HOST_COMPILE_H

/* Size before speed: the SD card's mod region is small on this generation.
 * Include this header before any other, so that inline functions agree. */
#if defined(__arm__) && !defined(__clang__)
#pragma GCC optimize ("Os")
#endif

/* Host state either core reads, in the shared uncached mapping (X70_SHARED's section). */
#if defined(__APPLE__)
#define FM_FOCAL_SHARED __attribute__((section("__DATA,__x70_shared")))
#else
#define FM_FOCAL_SHARED FM_FOCAL_SHARED_(__COUNTER__)
#define FM_FOCAL_SHARED_(n) FM_FOCAL_SHARED__(n)
#define FM_FOCAL_SHARED__(n) __attribute__((section(".x70mod.shared.focal_host" #n)))
#endif

#endif
