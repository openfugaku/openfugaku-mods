#include "fm_playback_buttons.h"

unsigned int FM_PlaybackButtons_override;

int FM_PlaybackButtons_runCustom(const struct FM_PlaybackActions *actions, unsigned int key)
{
    int result;
    switch (key) {
    case FM_PLAYBACK_TRIMMING:
        result = actions->trim();
        if (result == 2 || result == 0x58)
            actions->set_scene(0x1a);
        return result;
    case FM_PLAYBACK_ROTATE:
        result = actions->rotate();
        if (result == 0x58 || result == -1) {
            actions->set_scene(0x12);
            if (actions->rotate_query() == 1)
                actions->rotate_update();
        }
        return result;
    case FM_PLAYBACK_LINK:
        actions->ui_mode(0xb);
        actions->instax_mode(1);
        result = actions->instax();
        if (result == 2)
            actions->set_scene(0x20);
        return result;
    default:
        return 0;
    }
}

int FM_PlaybackButtons_runBluetooth(const struct FM_PlaybackActions *actions, unsigned int key)
{
    if (__atomic_load_n(&FM_PlaybackButtons_override, __ATOMIC_ACQUIRE))
        return 0;
    if (FM_PlaybackButtons_stockKey(key)) {
        unsigned int idle = 0;
        /* Zero is inactive. Keep the selected key available for every read
         * in the synchronous stock dispatcher. */
        if (__atomic_compare_exchange_n(&FM_PlaybackButtons_override, &idle, key + 1,
                                        false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            int result = actions->stock();
            __atomic_store_n(&FM_PlaybackButtons_override, 0, __ATOMIC_RELEASE);
            return result;
        }
    } else {
        return FM_PlaybackButtons_runCustom(actions, key);
    }
    return 0;
}

/* These entries have identity keys and no auxiliary values. The stock
 * existence check calls the mapper and reads its status word separately. */
int FM_PlaybackButtons_mapIdentity(int value, int mode, int kind, volatile uint32_t *status)
{
    bool valid = value >= 0 && (unsigned int)mode <= 1 && (unsigned int)kind <= 1;
    *status = valid ? 0 : 1;
    return valid ? value : 0;
}

bool FM_PlaybackButtons_identityKey(unsigned int setting, int value)
{
    return setting == FM_PLAYBACK_SETTING && FM_PlaybackButtons_customKey((unsigned int)value);
}

int FM_PlaybackButtons_instaxAvailabilityMode(int mode, bool enabled, int (*usb_state)(int))
{
    /* The stock row's comparison only vetoes mode 3. Supply a passing
     * mode to that comparison when AUTO is selected and USB is idle. */
    if (mode == 3 && enabled && !usb_state(0xd))
        return 0;
    return mode;
}
