#include "held_keys.h"

int FM_FocalHeldKeys_test(const volatile struct FM_FocalHeldKeys *keys,
                               unsigned int code)
{
    unsigned int index;
    for (index = 0; index < FM_FOCAL_HELD_KEY_SLOTS; ++index)
        if (keys->entry[index].held && keys->entry[index].code == code) return 1;
    return 0;
}

int FM_FocalHeldKeys_set(volatile struct FM_FocalHeldKeys *keys,
                              unsigned int code)
{
    unsigned int index;
    if (FM_FocalHeldKeys_test(keys, code)) return 1;
    for (index = 0; index < FM_FOCAL_HELD_KEY_SLOTS; ++index)
        if (!keys->entry[index].held) {
            keys->entry[index].code = code;
            keys->entry[index].held = 1;
            return 1;
        }
    return 0;
}

void FM_FocalHeldKeys_clear(volatile struct FM_FocalHeldKeys *keys,
                                 unsigned int code)
{
    unsigned int index;
    for (index = 0; index < FM_FOCAL_HELD_KEY_SLOTS; ++index)
        if (keys->entry[index].held && keys->entry[index].code == code) {
            keys->entry[index].held = 0;
            keys->entry[index].code = 0;
            return;
        }
}

int FM_FocalHeldKeys_any(const volatile struct FM_FocalHeldKeys *keys)
{
    unsigned int index;
    for (index = 0; index < FM_FOCAL_HELD_KEY_SLOTS; ++index)
        if (keys->entry[index].held) return 1;
    return 0;
}
