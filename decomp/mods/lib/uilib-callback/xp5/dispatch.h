#ifndef FM_UILIB_XP5_DISPATCH_H
#define FM_UILIB_XP5_DISPATCH_H

#include <stdbool.h>
#include <stdint.h>

struct fm_uilib_dispatch {
    uint16_t channel;
    uint16_t message;
    unsigned int unit;
    bool wide_fields;
};

extern const struct fm_uilib_dispatch fm_uilib_dispatch;

#endif
