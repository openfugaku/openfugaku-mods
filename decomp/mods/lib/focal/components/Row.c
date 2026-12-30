#include "focal_components.h"
#include "components_internal.h"

enum Focal_FocusState Focal_FocusState_forItem(
    enum Focal_FocusScope focus_scope,
    enum Focal_FocusScope item_scope, int current)
{
    if (!current) return FOCAL_FOCUS_NONE;
    return focus_scope == item_scope ? FOCAL_FOCUS_FOCUSED :
        FOCAL_FOCUS_SELECTED;
}

unsigned int Focal_Row_hash(const struct Focal_Row *row)
{
    /* FNV-1a over the prepared row. prepare_row zeroes it, so padding bytes
     * are the same for equal rows. */
    const unsigned char *bytes = (const unsigned char *)row;
    unsigned int hash = 2166136261u, i;
    for (i = 0; i < sizeof *row; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

const struct Focal_Row *Focal_ListPage_row(const struct Focal_ListPage *page,
                                            unsigned int index)
{
    static const struct Focal_Row empty = {0};
    return index < FOCAL_LIST_ROWS ? &page->rows[index] : &empty;
}
