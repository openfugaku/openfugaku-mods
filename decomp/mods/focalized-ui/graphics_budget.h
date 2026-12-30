#ifndef FOCALIZED_GRAPHICS_BUDGET_H
#define FOCALIZED_GRAPHICS_BUDGET_H

/* X70 read-only allocator probe, 2026-11-03T05:59:27Z: 4,022,912 free
 * contiguous bytes of 5,242,880 in stock's graphics allocator.
 * Matching observations: SHA-256
 * c021069eaff392082c95f262c3519114dae53dba53e07f4956b3f8a16b951a23.
 * Reserve 2 MiB for page artwork, including its RGBA4444 raster surface;
 * this leaves 1,925,760 bytes for resident atlases and GL frame storage.
 * Allocation is lazy, and a screen that exceeds its budget fails explicitly. */
#define FOCALIZED_ARTWORK_BUDGET_BYTES (2u * 1024u * 1024u)

#endif
