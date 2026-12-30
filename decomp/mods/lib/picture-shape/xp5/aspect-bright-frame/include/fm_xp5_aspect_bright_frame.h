#ifndef FM_XP5_ASPECT_BRIGHT_FRAME_H
#define FM_XP5_ASPECT_BRIGHT_FRAME_H

#include <stdbool.h>
#include <stdint.h>

struct FM_Xp5AspectBrightFrameBinding {
    uint32_t borrowed_code;
    uint32_t seven_six_code;
    bool (*hidden)(void);
    void (*applied_ratio)(unsigned short ratio[2]);
    uint64_t (*contrast)(void);
    bool (*large_classic_picture)(void);
    int (*native)(const unsigned short ratio[2]);
    void (*crop)(const unsigned short ratio[2], const uint32_t base[2], uint32_t out[2]);
    /* Draw a stock box with color {50, 255, 255, 255} in alpha/B/G/R order. */
    void (*draw_line)(uint16_t left, uint16_t top, uint16_t width, uint16_t height);
};

/* Bind from boot settings before stock aspect apply. The callback table must
 * have static lifetime. Hooks still install on the first eligible apply. */
void FM_Xp5AspectBrightFrame_bind(const struct FM_Xp5AspectBrightFrameBinding *callbacks);

/* Attempt the deferred install after the caller has handled a stock aspect apply. */
void FM_Xp5AspectBrightFrame_tryHooks(void);

#endif
