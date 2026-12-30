#include "fm_flash_balance.h"

static int clamp(int thirds)
{
    if (thirds > FM_FLASH_BALANCE_MOST) return FM_FLASH_BALANCE_MOST;
    if (thirds < -FM_FLASH_BALANCE_MOST) return -FM_FLASH_BALANCE_MOST;
    return thirds;
}

static bool can_meter(const struct FM_FlashShot *shot)
{
    if (shot->unit == FM_FlashUnit_CAMERA_SET)
        return shot->power == FM_FlashPower_METERED || shot->power == FM_FlashPower_MANUAL;
    return shot->unit == FM_FlashUnit_SET_ON_FLASH && shot->power == FM_FlashPower_METERED;
}

bool FM_FlashBalance_apply(struct FM_FlashShot *shot, const struct FM_FlashStill *still)
{
    if (!still->on || !can_meter(shot)) return false;
    shot->exposure = clamp(clamp(shot->exposure) + clamp(still->background));
    shot->flash_exposure = 0;
    shot->power = FM_FlashPower_METERED;
    if (shot->automatic_shutter) {
        shot->slow_sync = true;
        if (shot->automatic_sensitivity && shot->slowest_shutter < still->slowest_shutter)
            shot->slowest_shutter = still->slowest_shutter;
    }
    if (still->faces && shot->autofocus) shot->faces = shot->eyes = shot->focus_first = true;
    return true;
}
