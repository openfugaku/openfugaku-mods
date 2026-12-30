#ifndef FOCAL_RETAINED_H
#define FOCAL_RETAINED_H

/* Retained subtrees: a component's layers and state kept while another
 * subtree with the same element ids is live (a page pushed under another, a
 * page sliding out). Retaining renames every layer of the subtree (its root
 * to the retained id, the others to ids derived from it), clears their
 * interactive flags so nothing hits them, and suspends the subtree's state
 * records under the retained id; restoring undoes all three. Owners cannot
 * receive input under their suspended names. Nothing here knows about
 * menus. */

#include "focal_ui.h"

/* One per tree slot, the caller's: a retained layer's own id and flags. */
struct Focal_RetainedLayer {
    uint32_t id, owner; /* owner: the retained id holding it; 0 free */
    uint16_t flags;
};

struct Focal_Retained {
    uint32_t id;        /* the root's retained id; 0 when nothing is held */
    uint16_t root;      /* the root's slot */
    uint16_t count;     /* layers held */
    /* The root's frame when retained, for FOCAL_LAYER_RETAIN. */
    float x, y, width, height;
};

/* Retain the subtree at slot `root` under `retained_id` (unused by any live
 * layer, as every derived id must be). `saved` has one entry per tree slot.
 * Return 1, or 0 with nothing changed (already holding or ids in use). Not
 * while a pass has declared layers of the subtree. A lazy list's rows out of
 * view are held too, unless the caller trims them first. */
int Focal_retain(struct Focal_Retained *retained,
                  struct Focal_RetainedLayer *saved, uint16_t root,
                  uint32_t retained_id);
/* Give the layers back their ids and flags and resume their records.
 * Return 1, or 0 when nothing is held or the subtree is gone (removed with
 * its parent), which only forgets it. */
int Focal_Retained_restore(struct Focal_Retained *retained,
                            struct Focal_RetainedLayer *saved);
/* Remove the subtree (when its root still has the retained id) and forget
 * it; its records are reclaimed with their layer. */
void Focal_Retained_dispose(struct Focal_Retained *retained,
                             struct Focal_RetainedLayer *saved);

/* During a pass: declare the retained root (FOCAL_LAYER_RETAIN) at its saved
 * frame, floating over its parent at `z`. Nothing when nothing is held. */
void Focal_Retained_declare(const struct Focal_Retained *retained, int16_t z);

static inline int Focal_Retained_held(const struct Focal_Retained *retained)
{
    return retained->id != 0;
}

#endif
