/* Focus presets on the X-Processor 4: one absolute MF request per move.
 *
 * FM_FocusPreset_request moves the lens to a saved distance in MF:
 *   saved millimeters -> reference coordinate (camera/preset-scale, the stock distance tables)
 *   -> stock's SNAPMF request (request.c), which the lens service resolves and drives.
 * The lens position in that frame, the instant AF route and the place of the mark are not known here, so the body
 * links camera/no-preset-position for the rest of the interface. The hyperfocal target (hyperfocal.c) is what SET
 * HYPERFOCAL moves to; the distance row does not offer it yet (FM_FocusPreset_hasHyperfocal). */
#include "x70mod.h"
#include "../../include/fm_focus_preset.h"
#include "fm_focus_scale.h"
#include "request.h"

extern volatile unsigned char ui_mode, input_focus_mode;

enum { FOCUS_MODE_MF = 0 };

/* Saved targets are millimeters with the native infinity scalar, as on the X-Processor Pro (camera/preset-scale);
 * the default is distance_m 1. */
X70_SHARED int snap_target = 1000;
X70_SHARED int snap_tolerance, snap_min_position = -32767, snap_max_position = 32767;
X70_SHARED int snap_overshoot, snap_approach = 1, snap_reversal_offset;
X70_SHARED unsigned int snap_hyperfocal, snap_hyperfocal_once;
X70_SHARED int snap_coc_um = 20;
/* Counters for guides: requests posted, and the last refusal (1 not MF, 2 no target, 3 no reference, 4 refused by
 * stock) with its target and reference. */
X70_SHARED unsigned int FM_FocusXp4_presetMoves, FM_FocusXp4_presetRefusal;
X70_SHARED int FM_FocusXp4_presetTarget, FM_FocusXp4_presetReference;

int FM_FocusPreset_available(void) { return 1; }
int FM_FocusPreset_hasHyperfocal(void) { return 0; }
unsigned int FM_FocusPreset_uiMode(void) { return ui_mode; }
int FM_FocusPreset_modeOk(void) { return input_focus_mode == FOCUS_MODE_MF; }

static int refuse(unsigned int reason)
{
    FM_FocusXp4_presetRefusal = reason;
    return 0;
}

int FM_FocusPreset_request(int target)
{
    int reference, result;
    if (!FM_FocusPreset_modeOk()) return refuse(1);
    if (target <= 0) return refuse(2);
    FM_FocusXp4_presetTarget = target;
    if (!FM_FocusScale_scalarToReference((unsigned int)target, &reference)) return refuse(3);
    FM_FocusXp4_presetReference = reference;
    if (!FM_FocusXp4_submitReference(reference, &result)) return refuse(4);
    FM_FocusXp4_presetRefusal = 0;
    ++FM_FocusXp4_presetMoves;
    return 1;
}
