/* Stock sets the repeat times of all its keys through one function, after it has
 * noted the kind of screen; the shooting screen's calls pass unchanged. X-H2S 7.30. */
#include "api.h"
#include "fm_hook.h"
#include "../include/fm_key_repeat.h"

static int setKeyRepeat(uint32_t physicalKey, int delayMs, int intervalMs)
{
    const uint32_t mode = ui_repeat_mode_current;
    return FM_STOCK(ui_scanner_set_key_repeat)(physicalKey, FM_KeyRepeat_delay(mode, delayMs),
                                               FM_KeyRepeat_interval(mode, intervalMs));
}
FM_HOOK_ENTRY(ui_scanner_set_key_repeat, setKeyRepeat);
