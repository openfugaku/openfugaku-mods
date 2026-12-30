/* Live view for an extension-only change. See README "Live view".
 *
 * Live view re-imports HIGHLIGHT, SHADOW and COLOR (dcfu_import_scan_configuration,
 * where engine.c latches the extension) only after s53c_refresh_cached_profile
 * finds a changed snapshot word and marks dcf_change_flags[3]. Moving between
 * an extension and the stock value under it changes no stock word, so nothing
 * marks it. Each wrapper runs the stock update unchanged, then, while the
 * latch is stale, marks the flag exactly as the stock update does for a
 * changed word of that setting. */
#include "api.h"
#include "x70mod.h"
#include "tone_steps.h"
#include "settings/snapshot_change_fields.h"

struct s53c_status_snapshot;
void s53c_refresh_cached_profile(const struct s53c_status_snapshot *source);
/* Snapshot words read by dcfu_import_scan_configuration: +0x18 COLOR
 * (scan_set_option_110), +0x64 HIGHLIGHT (scan_set_checked_kind), +0x68
 * SHADOW (0x010a60b8). */
void dcfu_update_snapshot_value_18(const struct s53c_status_snapshot *source);
void dcfu_update_snapshot_value_64(const struct s53c_status_snapshot *source);
void dcfu_update_snapshot_value_68(const struct s53c_status_snapshot *source);

static void mark_stale(unsigned int axis)
{
    if (tone_steps_stale(axis) && (dcf_change_flags.enable_0c & 0x80U))
        dcf_change_flags.flags[3] |= 1;
}
static void highlight_update(const struct s53c_status_snapshot *source)
{ dcfu_update_snapshot_value_64(source); mark_stale(0); }
static void shadow_update(const struct s53c_status_snapshot *source)
{ dcfu_update_snapshot_value_68(source); mark_stale(1); }
static void color_update(const struct s53c_status_snapshot *source)
{ dcfu_update_snapshot_value_18(source); mark_stale(2); }
FM_HOOK_CALL(s53c_refresh_cached_profile, dcfu_update_snapshot_value_64, 1, highlight_update);
FM_HOOK_CALL(s53c_refresh_cached_profile, dcfu_update_snapshot_value_68, 1, shadow_update);
FM_HOOK_CALL(s53c_refresh_cached_profile, dcfu_update_snapshot_value_18, 1, color_update);
