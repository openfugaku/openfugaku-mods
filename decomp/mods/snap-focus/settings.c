/* snap-focus settings: FUJIMOD/SETTINGS.JSN [snap_focus], through lib/settings.
 *
 * Keys (generated schema): distance_m (meters, zero for infinity),
 * enabled, hyperfocal (the target follows the live aperture). The library
 * loads the section after boot and saves it after a double tap or menu
 * confirmation; it serializes the card requests and validates values. This
 * file owns typed publication and capture. */
#include "snap_focus.h"
#include "x70_json.h"
#include "../lib/settings/generated/snap_focus.h"

static char buffer[0x400];

/* After a load: the label and the badge follow the loaded target. */
static void applied(int used)
{
    (void)used;
    snap_recompose();
    FM_FocusPreset_redraw();
}
static int settings_decode(const char *text,int length)
{
    settings_snap_focus_t candidate;
    if(json_parse_settings_snap_focus_with_len(text,length,&candidate))return -22;
    int target;
    if(FM_FocusPreset_distanceToTarget(candidate.distance_m,&target))return -22;
    snap_target=target;snap_enabled=candidate.enabled;snap_hyperfocal=candidate.hyperfocal;
    return 1;
}
static int settings_encode(struct x70_json_writer *writer)
{
    settings_snap_focus_t candidate;
    json_defaults_settings_snap_focus(&candidate);
    if(FM_FocusPreset_targetToDistance(snap_target,&candidate.distance_m))return -22;
    candidate.enabled=!!snap_enabled;
    candidate.hyperfocal=!!snap_hyperfocal;
    return json_emit_settings_snap_focus(&candidate,0,writer);
}
FM_NATIVE_SETTINGS_SECTION(snap_settings, WHEN_READY, "snap_focus", settings_decode, settings_encode,
                           buffer, sizeof buffer, applied);
