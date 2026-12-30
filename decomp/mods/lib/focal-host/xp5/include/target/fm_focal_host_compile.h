#ifndef FM_FOCAL_HOST_COMPILE_H
#define FM_FOCAL_HOST_COMPILE_H

/* Host state either core reads, in the shared placement (X70_SHARED's section). */
#if defined(__APPLE__)
#define FM_FOCAL_SHARED __attribute__((section("__DATA,__x70_shared")))
#else
#define FM_FOCAL_SHARED FM_FOCAL_SHARED_(__COUNTER__)
#define FM_FOCAL_SHARED_(n) FM_FOCAL_SHARED__(n)
#define FM_FOCAL_SHARED__(n) __attribute__((section(".x70mod.shared.focal_host" #n)))
#endif

/* This generation's mod memory is small: a page lays out up to this much
 * (fm_focal_host_limits.h). */
#define FM_FOCAL_ELEMENTS 100u
#define FM_FOCAL_ITEMS 1536u
#define FM_FOCAL_TEXT_BYTES 4096u

#endif
