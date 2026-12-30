/* Battery page: capacity at full, battery health and time left. The caller reads the batteries and
 * draws the canvas; see README.md. */
#ifndef FM_BATTERY_PAGE_H
#define FM_BATTERY_PAGE_H

#include <stdint.h>

struct FM_BatteryPack {
    uint16_t percent, full_mah, remaining_mah; /* percent as the camera shows it */
    uint8_t health, present;
};

struct FM_BatteryPageInput {
    struct FM_BatteryPack pack[3]; /* body, grip left, grip right */
    uint8_t usb_power;
    uint32_t ticks_10ms; /* may wrap */
    uint16_t layout_w;   /* the screen's layout width; outside 320..1920 counts as 640 */
};

/* The drain history. The caller owns it, zeroed at start; its fields belong to the library. */
#define FM_BATTERY_PAGE_HISTORY 40
struct FM_BatteryPageState {
    struct { uint32_t ticks, remaining; } history[FM_BATTERY_PAGE_HISTORY];
    uint32_t head, count, last_remaining;
    uint32_t estimate; /* minutes left and a valid bit in one word: the drawing task never sees half an update */
};

/* Positions and sizes are for a 720 x 480 layout. A string is valid only during the call. */
struct FM_BatteryPageCanvas {
    void (*text)(int x, int y, const char *string, unsigned size, uint32_t rgb);
    void (*box)(int x, int y, int w, int h, uint32_t rgb);
};

/* Call from one task whenever new values are in, also while the page is closed; it keeps one per 14 s or more.
 * Does not read layout_w. */
void FM_BatteryPage_sample(struct FM_BatteryPageState *state, const struct FM_BatteryPageInput *input);

/* May run on another task than FM_BatteryPage_sample. Does not read ticks_10ms. */
void FM_BatteryPage_draw(const struct FM_BatteryPageState *state, const struct FM_BatteryPageInput *input,
                         const struct FM_BatteryPageCanvas *canvas);

#endif
