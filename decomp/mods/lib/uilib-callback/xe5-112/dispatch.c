#include "../xp5/dispatch.h"

const struct fm_uilib_dispatch fm_uilib_dispatch = {
    .channel = 0x5f,
    .message = 0x140b,
    .unit = 0,
    .wide_fields = true,
};
