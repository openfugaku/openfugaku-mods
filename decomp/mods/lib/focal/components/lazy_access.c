/* The list and scroll accessors OptionList and LivePicker expose. Both
 * components place their list and scroll view as child parts of their root. */
#include "components_internal.h"
#include "focal_lazy_list.h"
#include "focal_scroll_view.h"

#include <string.h>

uint32_t Focal__lazyFocused(uint32_t owner, unsigned int rows_part)
{
    if (!owner) return FOCAL_LAZY_NO_FOCUS;
    return Focal_LazyList_focused(Focal_childID(owner, rows_part),
                                  FOCAL_LAZY_NO_FOCUS);
}

int Focal__lazyRows(uint32_t owner, unsigned int rows_part,
                    struct Focal_LazyRows *out)
{
    if (!out) return 0;
    if (!owner) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    return Focal_LazyList_rows(Focal_childID(owner, rows_part), out);
}

void Focal__lazyScrollMetrics(uint32_t owner, unsigned int scroll_part,
                              struct Focal_ScrollMetrics *out)
{
    if (!out) return;
    if (!owner || !Focal_ScrollView_metrics(
            Focal_childID(owner, scroll_part), out))
        memset(out, 0, sizeof *out);
}

int Focal__lazyScrollTo(uint32_t owner, unsigned int scroll_part, float offset,
                        int immediate, uint32_t now_ms)
{
    return owner && Focal_ScrollView_scrollToID(
        Focal_childID(owner, scroll_part), offset, immediate, now_ms);
}
