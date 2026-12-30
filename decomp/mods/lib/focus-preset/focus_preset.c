/* The preset in effect; lens geometry and labels belong to the body
 * (lib/focus fm_focus_preset.h). */
#include "fm_focus_preset.h"
#include "fm_focus_preset_target.h"

#define READ(value) (*(volatile __typeof__(value) *)&(value))

/* Refusal leaves the caller's target untouched. No saved-distance fallback:
 * using it would silently turn an unavailable hyperfocal request into a move
 * to a different distance. */
int snap_current_target(int *target)
{
    if (READ(snap_hyperfocal) || READ(snap_hyperfocal_once))
        return FM_FocusPreset_hyperfocalTarget(target);
    *target = READ(snap_target);
    return 1;
}

const char *snap_target_text(int target, char *out)
{
    return FM_FocusPreset_targetText(target,
        !!(READ(snap_hyperfocal) || READ(snap_hyperfocal_once)), out);
}
