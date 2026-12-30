/* Listing the recipe files of the SD card. The catalog that holds what was
 * found belongs to the caller. */
#ifndef FM_RECIPE_LISTING_H
#define FM_RECIPE_LISTING_H

#include "fm_cardio.h"
#include "fm_recipe_names.h"

/* Lists one folder after the other through the caller's job and entries. */
struct FM_RecipeListing {
    struct FM_CardioJob *job;
    struct FM_CardioEntry *entries;
    int capacity;
    const char *pattern;
    int folder;                     /* the folder being listed */
    bool started;
};
enum FM_RecipeListed {
    FM_RECIPE_LISTED,               /* the entries are this folder's */
    FM_RECIPE_LISTING,              /* ask again when the job has completed */
    FM_RECIPE_LISTING_REFUSED,      /* nothing started: ask again later */
    FM_RECIPE_LISTING_FAILED,       /* the folder's content is not known */
};
/* Back to the first folder. */
void FM_RecipeListing_restart(struct FM_RecipeListing *);
/* Starts the folder's listing, or answers what became of it. */
enum FM_RecipeListed FM_RecipeListing_poll(struct FM_RecipeListing *);
/* The recipe file at `index` of what was listed; NULL for a folder, a volume
 * label or another file. */
const struct FM_CardioEntry *FM_RecipeListing_file(const struct FM_RecipeListing *, int index);
/* The folder held no more files than the entries have room for. */
bool FM_RecipeListing_whole(const struct FM_RecipeListing *);
/* The next folder; false after the last. */
bool FM_RecipeListing_next(struct FM_RecipeListing *);

#endif
