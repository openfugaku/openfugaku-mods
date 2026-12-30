/* Whose values the live settings are: CURRENT's, with the user's edits, or
 * another recipe's. */
#include "recipes.h"

/* A recipe's own values are not the user's edits of CURRENT. Applying one
 * commits its white balance through stock, which emits FM_SettingApplied
 * while the old recipe is still CURRENT, and a preview that puts the entry
 * settings back does the same. Until a Q/Fn preview of another recipe or a
 * development ends, the live settings are not CURRENT's at all. */
int recipes_live_is_current(void)
{
    int shown = recipes_preview_selection();
    if (recipes_applying() || recipes_preview_restoring() || recipes_scope_active() || recipes_development_active())
        return 0;
    return shown < 0 || (shown < 7 && !recipes_preview_stock() && recipes_slot_file(shown + 1) == recipes_current());
}
