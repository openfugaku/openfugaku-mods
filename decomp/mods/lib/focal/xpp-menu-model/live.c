/* A live picker's applied choice and the groups its focus passes (focal_xpp_menu_model.h). */
#include "focal_xpp_menu_model.h"
#include <limits.h>

static int same_group(const struct Focalized_XppChoices *choices, unsigned int a, unsigned int b)
{
    const struct Focalized_XppChoice *first = &choices->choice[a], *second = &choices->choice[b];
    return first->parent_key && first->parent_key == second->parent_key &&
        first->property == second->property;
}

/* The choice with `key` in the group of choice `index`, or the count. */
static unsigned int group_choice(const struct Focalized_XppChoices *choices, unsigned int index,
                                 unsigned int key)
{
    unsigned int at;
    for (at = 0; at < choices->count; ++at)
        if (same_group(choices, index, at) && choices->choice[at].key == key) return at;
    return choices->count;
}

void Focalized_xppLiveOpen(const struct Focalized_XppChoices *choices,
                           struct Focalized_XppLivePicker *live)
{
    live->applied = choices->current < choices->count ? choices->current : choices->count;
    /* The group of the choice in use holds that choice. */
    live->group_held = live->applied < choices->count && choices->choice[live->applied].parent_key ?
        live->applied : choices->count;
}

int Focalized_xppLiveApply(const struct Focalized_XppChoices *choices,
                           struct Focalized_XppLivePicker *live, unsigned int index)
{
    unsigned int held_key = UINT_MAX;
    int arrives;
    if (index >= choices->count) return 0;
    arrives = live->applied >= choices->count || !same_group(choices, live->applied, index);
    /* The group the focus leaves takes its own choice back through the stock path that changed
     * it, while the camera still holds one of the group's choices, as inside stock's own list. */
    if (arrives && live->applied < choices->count && live->group_held < choices->count &&
        live->group_held != live->applied) {
        if (!Focalized_xppMenuApplyChoice(choices, live->group_held)) return 0;
        live->applied = live->group_held;
    }
    if (!Focalized_xppMenuApplyGroupChoice(choices, index, &held_key)) return 0;
    /* What the group held is what stock's parent row took on the way to the choice. */
    if (arrives) live->group_held = group_choice(choices, index, held_key);
    live->applied = index;
    return 1;
}
