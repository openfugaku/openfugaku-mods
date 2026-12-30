/* When the settings engine may touch the SD card or a section's owner on
 * X-Processor II: REC with no operation in progress. */
#include "../include/target/fm_settings_platform.h"
#include "fm_native_state.h"
#include "fm_sd_card_hold.h"
#include "x70_lifetime.h"

/* While stock waits for these saves before it closes the SD card, no picture is being taken any more. */
int FM_SettingsGate_idle(void) { return FM_SdCardHold_active() || FM_NativeState_recIdle(); }

int FM_SettingsGate_play(void) { return 0; }
int FM_SettingsGate_inPlay(void) { return 0; }
int FM_SettingsGate_begin(void) { return 1; }
void FM_SettingsPlatform_prepare(void) {}

#ifdef FM_SETTINGS_NAMED_DOCUMENTS
void *FM_SettingsPlatform_allocate(unsigned int bytes) { return x70_malloc(bytes); }
void FM_SettingsPlatform_release(void *block) { x70_free(block); }
#endif
