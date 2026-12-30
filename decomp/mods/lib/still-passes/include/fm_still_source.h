#ifndef FM_STILL_SOURCE_H
#define FM_STILL_SOURCE_H

/* The plane an encode reads its picture from, on a body whose encoder reads a plain 4:2:2 raster (still-passes/xpp/held),
 * for code that changes how much of it the file gets. */
#include "fm_still_passes.h"

typedef struct {
    uintptr_t address;              /* the plane's first byte */
    uint32_t stride;                /* bytes from a row to the next */
    FM_StillRect window;            /* the part the encoder reads */
} FM_StillPlaneWindow;

typedef struct {
    const void *encode;             /* names this encode until it ends */
    FM_StillPlaneWindow plane;
} FM_StillSource;

/* The source of the still a pass is latched for. false when the encode names no plane. */
bool FM_StillSourceOf(const FM_StillShot *, FM_StillSource *);

/* Whether the passes will take a picture in this plane. Known before its encode begins. */
bool FM_StillPlaneAccepted(const FM_StillPlaneWindow *);

/* The encoder reads only `window` of the plane, and the file has its size. For a pass's cleanup, as the last of the chain:
 * a pass after it would still draw on the whole picture. */
void FM_StillSourceNarrow(const FM_StillSource *, FM_StillRect window);

/* The cores reach all of this memory under its own address now, as ordinary memory they may read and write. For memory a pass
 * got elsewhere for the encoder to read. */
bool FM_StillMemoryWritable(const void *memory, uint32_t bytes);

/* The encoder reads `plane` in place of the source, and the file has its window's size. For a pass's cleanup as above. The
 * caller has checked that the encoder can read it, and keeps it until the last encode of this file has ended. False, with the
 * encode as it was, when it does not read the source any more, or reads it from memory of another kind. */
bool FM_StillSourceReplace(const FM_StillSource *, const FM_StillPlaneWindow *plane);

#endif
