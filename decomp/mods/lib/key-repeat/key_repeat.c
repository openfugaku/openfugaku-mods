#include "fm_key_repeat.h"

static uint32_t stockTimes; /* 1: the switch is off */

int FM_KeyRepeat_fast(void)
{
    return !__atomic_load_n(&stockTimes, __ATOMIC_RELAXED);
}

void FM_KeyRepeat_setFast(int fast)
{
    __atomic_store_n(&stockTimes, !fast, __ATOMIC_RELAXED);
}

static int shorter(uint32_t mode, int stockMs, int minimumMs)
{
    if (mode != FM_KEY_REPEAT_MENU && mode != FM_KEY_REPEAT_PLAY && mode != FM_KEY_REPEAT_MULTI_MICRO)
        return stockMs;
    if (!FM_KeyRepeat_fast() || stockMs <= minimumMs)
        return stockMs;
    return stockMs / 2 < minimumMs ? minimumMs : stockMs / 2;
}

int FM_KeyRepeat_delay(uint32_t mode, int stockMs)
{
    return shorter(mode, stockMs, FM_KEY_REPEAT_MIN_DELAY_MS);
}

int FM_KeyRepeat_interval(uint32_t mode, int stockMs)
{
    return shorter(mode, stockMs, FM_KEY_REPEAT_MIN_INTERVAL_MS);
}
