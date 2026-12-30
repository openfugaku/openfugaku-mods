/* FUJIMOD SET-UP's one published state and its change event. */
#include "setup_internal.h"
#include "fm_mod_declarations.h"

/* The member offsets walkthroughs read this state by. A release image carries
 * no DWARF, so each offset is a named compiler constant in unloaded metadata;
 * tools/walkthroughs reads it as inventory.constant(). */
#define STATE_OFFSET(name) \
    const unsigned int fm_setup_state_##name##_offset \
    FM_WALKTHROUGH_LAYOUT = \
        __builtin_offsetof(struct FM_SetupState, name)
STATE_OFFSET(wifi);
STATE_OFFSET(ssid);
STATE_OFFSET(networks);
STATE_OFFSET(network_count);
STATE_OFFSET(update);
STATE_OFFSET(update_error);
STATE_OFFSET(release);
STATE_OFFSET(slot);
STATE_OFFSET(active);
STATE_OFFSET(wifi_error);
STATE_OFFSET(boot);
STATE_OFFSET(backup);
STATE_OFFSET(backup_name);
STATE_OFFSET(backups);
STATE_OFFSET(backup_count);
STATE_OFFSET(backups_listed);
STATE_OFFSET(backup_next);
STATE_OFFSET(body);
const unsigned int fm_setup_network_bytes
FM_WALKTHROUGH_LAYOUT = sizeof(struct FM_SetupNetwork);
const unsigned int fm_setup_version_bytes
FM_WALKTHROUGH_LAYOUT = sizeof(struct FM_SetupVersion);
const unsigned int fm_setup_text_bytes
FM_WALKTHROUGH_LAYOUT = FM_SETUP_TEXT;
const unsigned int fm_setup_ssid_bytes
FM_WALKTHROUGH_LAYOUT = FM_SETUP_SSID_BYTES;
const unsigned int fm_setup_error_code_offset
FM_WALKTHROUGH_LAYOUT = __builtin_offsetof(struct FM_SetupError, code);
const unsigned int fm_setup_error_text_offset
FM_WALKTHROUGH_LAYOUT = __builtin_offsetof(struct FM_SetupError, text);
const unsigned int fm_setup_error_text_bytes
FM_WALKTHROUGH_LAYOUT = FM_SETUP_ERROR_TEXT;


static struct FM_SetupState state = {
    .active = -1,
    .boot = FM_SETUP_BOOT_UNKNOWN,
};

FM_NOTICE_EVENT_DEFINE(FM_SetupChanged);

/* FM_SetupChanged belongs to the overlays phase: its subscribers (the page's
 * Focal wake) are not ready before FM_BootBackground, and SETTINGS.JSN can load
 * at FM_BootScreenOn. Changes before then only advance the revision. */
static volatile int publishing;

static void publish(void)
{
    publishing = 1;
}
FM_ON(FM_BootBackground, publish);

/* The page reads the state as it lays out, so the clock is current there. */
const struct FM_SetupState *FM_Setup_state(void)
{
    if (FM_Setup__refresh_clock) FM_Setup__refresh_clock(&state);
    if (FM_Setup__boot_sync) FM_Setup__boot_sync(&state);
    return &state;
}

struct FM_SetupState *FM_Setup__edit(void)
{
    return &state;
}

void FM_Setup__changed(void)
{
    ++state.revision;
    if (!publishing)
        return;
    if (FM_Setup__refresh_clock) FM_Setup__refresh_clock(&state);
    FM_SetupChanged_emit();
}

