#include "fm_recipe_listing.h"

void FM_RecipeListing_restart(struct FM_RecipeListing *listing)
{
    listing->folder = FM_RECIPE_CSETTING;
    listing->started = false;
}

enum FM_RecipeListed FM_RecipeListing_poll(struct FM_RecipeListing *listing)
{
    if (!listing->started) {
        /* Set first: the job can complete before the start returns. */
        listing->started = true;
        __sync_synchronize();
        if (!FM_Cardio_list(listing->job, FM_RecipeFolder_path(listing->folder), listing->pattern,
                            listing->entries, listing->capacity)) return FM_RECIPE_LISTING;
        listing->started = false;
        return FM_RECIPE_LISTING_REFUSED;
    }
    if (listing->job->state == FM_CARDIO_BUSY) return FM_RECIPE_LISTING;
    listing->started = false;
    return listing->job->state == FM_CARDIO_DONE ? FM_RECIPE_LISTED : FM_RECIPE_LISTING_FAILED;
}

const struct FM_CardioEntry *FM_RecipeListing_file(const struct FM_RecipeListing *listing, int index)
{
    const struct FM_CardioEntry *entry = &listing->entries[index];
    return !(entry->attributes & 0x18) && FM_RecipeFile_valid(entry->name) ? entry : 0;
}

bool FM_RecipeListing_whole(const struct FM_RecipeListing *listing)
{
    return listing->job->state == FM_CARDIO_DONE && listing->job->seen <= listing->job->count;
}

bool FM_RecipeListing_next(struct FM_RecipeListing *listing)
{
    listing->started = false;
    return ++listing->folder < FM_RECIPE_FOLDERS;
}
