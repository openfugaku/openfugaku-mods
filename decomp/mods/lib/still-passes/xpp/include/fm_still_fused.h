#ifndef FM_STILL_XPP_FUSED_H
#define FM_STILL_XPP_FUSED_H

#include "xpp_still_offer.h"

enum { FM_STILL_XPP_FUSED_PASSES = 12 };

typedef struct {
    const FM_StillPass *pass;       /* NULL or not wanted: the slot is skipped */
    const void *settings;
    bool wanted;
} FM_StillXppFusedPass;

typedef struct {
    unsigned int traversals;        /* walks over the plane, of them written: */
    unsigned int writing;
    /* Rows handed to stage and analysis callbacks, in 1024-byte units of plane data. */
    unsigned int read_kib, written_kib;
} FM_StillXppFusedCost;

/* Scratch for the passes' declared slots, all of them live at once; 0: these passes cannot be fused. */
size_t FM_StillXppFusedScratch(const FM_StillXppFusedPass *, size_t count);

/* Run the passes in order over one band after another, so a row meets every pass while it is
 * cached. *taking gets a bit for each pass that changed the picture. WITHHELD: stopped early;
 * the caller cleans the plane, if it is still mapped. */
FM_StillResult FM_StillXppRunFused(const FM_StillXppStock *, const FM_StillXppFusedPass *, size_t count,
                                  unsigned char *scratch, const FM_StillShot *, unsigned int *taking,
                                  FM_StillXppFusedCost *);

#endif
