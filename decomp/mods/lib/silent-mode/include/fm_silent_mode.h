/* Silent mode's rules: the held key that switches it, and the settings that then
 * read differently. The caller hands in the camera's events and answers; see
 * README.md. */
#ifndef FM_SILENT_MODE_H
#define FM_SILENT_MODE_H

#include <stdint.h>

/* The key to hold: LIGHT. A build for a camera without it (the emulator) defines
 * another one here. */
#ifndef FM_SILENT_MODE_KEY
#define FM_SILENT_MODE_KEY 0x47u
#endif

/* Codes 0x8000 to 0x8fff are the camera's own events: a new exposure, a finished
 * request. They come several times a second. */
#define FM_SILENT_MODE_SYSTEM 8u

/* What a key event says about its key. */
#define FM_SILENT_MODE_PRESS 0u
#define FM_SILENT_MODE_REPEAT 0x400u
#define FM_SILENT_MODE_RELEASE 0x800u

#define FM_SILENT_MODE_HOLD_TICKS 80u /* 0.8 s */

/* Zeroed at the start. One task only. */
struct FM_SilentModeHold {
    uint32_t pressedAt;
    uint32_t armed; /* the key is down and this hold has not switched yet */
};

/* Hand in every event in order. Returns 1 when the key has been down for
 * FM_SILENT_MODE_HOLD_TICKS or more: at an event of the camera's own, at the key's
 * repeat, and at the latest when it is let go. LIGHT sends no repeats, so the
 * camera's events are the clock. The caller sets armed to 0 once it has switched;
 * until then it gets 1 again at the next event. Other keys and the eye sensor
 * change nothing. ticks10ms may wrap. */
int FM_SilentMode_hold(struct FM_SilentModeHold *hold, uint32_t code, unsigned phase, uint32_t ticks10ms);

/* Stock's setting ids and values on the X-H2S 7.30. */
#define FM_SILENT_MODE_MANNER 0x8f0        /* SOUND & FLASH: 1 is off for both */
#define FM_SILENT_MODE_SHUTTER_TYPE 0x826
#define FM_SILENT_MODE_ELECTRONIC 1
#define FM_SILENT_MODE_SHUTTER_TYPES 6     /* 0 to 5 */

/* Returns 1 and the forced answer in value, or 0 with value unchanged: stock answers. */
int FM_SilentMode_setting(int on, int setting, int *value);

/* The shutter type for the camera's engine: electronic when manner reads 1, else
 * stock's own. A type stock does not have is passed on as it is. */
int FM_SilentMode_shutterType(int manner, int type);

#endif
