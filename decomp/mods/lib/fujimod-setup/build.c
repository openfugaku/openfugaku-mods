/* This build's identity in the state: version, commit, date, the body and
 * firmware it runs on, and its mods. */
#include "setup_internal.h"
#include "private/build_info.h"

#include <string.h>

static void fill_build(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    const char *dash = 0;
    const char *at;

    memset(&state->build, 0, sizeof state->build);
    FM_Setup__copy_text(state->build.version, sizeof state->build.version, fujimod_version);
    FM_Setup__copy_text(state->build.date, sizeof state->build.date, fujimod_build_date);
    for (at = fujimod_full_version; *at; ++at)
        if (*at == '-')
            dash = at;
    if (dash)
        FM_Setup__copy_text(state->build.commit, sizeof state->build.commit, dash + 1);
    FM_Setup__copy_text(state->body, sizeof state->body, fujimod_body);
    FM_Setup__copy_text(state->firmware, sizeof state->firmware, fujimod_firmware_version);
    state->mods = fujimod_mods;
    state->mod_count = fujimod_mod_count;
    state->mods_available = fujimod_mods_available;
    FM_Setup__changed();
}
FM_ON(FM_BootScreenOn, fill_build);

