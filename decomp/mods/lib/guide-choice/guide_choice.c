#include "fm_guide_choice.h"

#if FM_GUIDE_CHOICE_READ
enum FM_FramingGuide FM_GuideChoice_saved(void) { return FM_StockFramingGuide_saved(); }
#endif

#if FM_GUIDE_CHOICE_ROWS
bool FM_GuideChoice_commit(enum FM_FramingGuide guide) { return FM_StockFramingGuideRows_commit(guide); }
bool FM_GuideChoice_addRows(const struct FM_StockFramingGuideRowsOwner *owner)
{
    return FM_StockFramingGuideRows_add(owner);
}
void FM_GuideChoice_changed(void) { FM_StockFramingGuideRows_changed(); }
#elif FM_GUIDE_CHOICE_COMMIT
bool FM_GuideChoice_commit(enum FM_FramingGuide guide) { return FM_StockFramingGuide_commit(guide); }
#endif

#if FM_GUIDE_CHOICE_SWITCH
void FM_GuideChoice_restore(enum FM_FramingGuide guide) { FM_StockFramingGuide_restore(guide); }
bool FM_GuideChoice_shown(void) { return FM_StockFramingGuide_shown(); }
void FM_GuideChoice_show(bool shown) { FM_StockFramingGuide_show(shown); }
#endif
