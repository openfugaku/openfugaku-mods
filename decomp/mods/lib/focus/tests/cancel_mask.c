#include "fm_focus_xp5.h"

#include <stdio.h>

enum { S1 = 0x39, MAGNIFICATION_BIT = 0x200 };

struct Case {
    const char *name;
    uint32_t event, stock, expected;
    struct FM_FocusXp5State state;
};

/* Policy, focus mode, display mode, LCD/EVF mode, record mode. The default state is manual
 * focus with magnification on, the single-screen display and a still shooting mode. */
#define STATE(policy, focus, display, evf, record) { policy, focus, display, evf, record }

static const struct Case cases[] = {
    {"manual focus, magnification on", S1, 0x000, 0x200, STATE(1, 0, 8, 0, 0x21)},
    {"magnification off", S1, 0x202, 0x202, STATE(0x0d, 0, 8, 0, 0x21)},
    {"single autofocus", S1, 0x000, 0x000, STATE(1, 2, 8, 0, 0x21)},
    {"continuous autofocus", S1, 0x202, 0x202, STATE(1, 1, 8, 0, 0x21)},
    {"two screens", S1, 0x000, 0x000, STATE(1, 0, 0x0b, 0, 0x21)},
    {"optical viewfinder switch", S1, 0x000, 0x000, STATE(1, 0, 8, 3, 0x21)},
    {"motion JPEG, stock cancels", S1, 0x202, 0x202, STATE(1, 0, 8, 0, 0x2d)},
    {"motion JPEG, stock keeps", S1, 0x000, 0x000, STATE(1, 0, 8, 0, 0x2d)},
    {"another event", 0x00, 0x262, 0x262, STATE(1, 0, 8, 0, 0x21)},
    {"half-press release event", 0x3a, 0x200, 0x200, STATE(1, 0, 8, 0, 0x21)},
    {"stock already cancels", S1, MAGNIFICATION_BIT, MAGNIFICATION_BIT, STATE(1, 0, 8, 0, 0x21)},
    {"other bits are kept", S1, 0x042, 0x242, STATE(1, 0, 8, 0, 0x21)},
};

int main(void)
{
    int failures = 0;
    for (unsigned int i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        uint32_t got = FM_FocusXp5_cancelMask(cases[i].event, cases[i].stock, &cases[i].state);
        if (got != cases[i].expected) {
            printf("FAIL %s: %#x, expected %#x\n", cases[i].name, got, cases[i].expected);
            ++failures;
        }
    }
    return failures != 0;
}
