/* One picture's exposure, flash and focus settings, and the same picture with a
 * chosen background level and people lit by the metered flash. */
#ifndef FM_FLASH_BALANCE_H
#define FM_FLASH_BALANCE_H

#include <stdbool.h>

/* Compensation is in thirds of a stop, as the camera counts it. */
enum { FM_FLASH_BALANCE_MOST = 15 };

enum FM_FlashUnit {
    FM_FlashUnit_NONE,           /* no flash up or attached */
    FM_FlashUnit_CAMERA_SET,     /* the camera chooses metered or manual power */
    FM_FlashUnit_SET_ON_FLASH,   /* a switch on the flash chooses it */
};

enum FM_FlashPower {
    FM_FlashPower_METERED,
    FM_FlashPower_MANUAL,
    FM_FlashPower_OTHER,         /* off, multi, commander, or not known */
};

/* What a feature wants of a still lit by flash. */
struct FM_FlashStill {
    bool on;                     /* false changes nothing at all */
    int background;              /* thirds of a stop from the owner's exposure */
    int slowest_shutter;         /* 1/n s for Auto ISO where the camera chooses the shutter; 0 leaves the owner's */
    bool faces;                  /* autofocus looks for faces, and the picture waits for focus */
    bool hold_highlights;        /* meter the background, as dark as its harshest highlights need */
};

struct FM_FlashShot {
    enum FM_FlashUnit unit;
    enum FM_FlashPower power;
    bool automatic_shutter;      /* the camera chooses the shutter speed (P and A) */
    bool slow_sync;
    int exposure;                /* thirds, the owner's exposure compensation */
    int flash_exposure;          /* thirds, the owner's flash compensation */
    bool automatic_sensitivity;
    int slowest_shutter;         /* 1/n s, Auto ISO's; 0 when it follows the lens */
    bool autofocus;              /* not MF */
    bool faces, eyes;            /* face detection, and eye detection of any kind */
    bool focus_first;            /* the picture waits for focus */
};

/* Move the background from the owner's exposure and light the subject at the
 * metered flash exposure. Slow sync lets the shutter reach the chosen background;
 * it is asked for only where the camera chooses the shutter, and Auto ISO then
 * keeps the shutter at `slowest_shutter` or faster while it has sensitivity left.
 * An owner's faster limit and their choice of eye stay. False, with the shot
 * unchanged, when it is off or no metered flash will fire. */
bool FM_FlashBalance_apply(struct FM_FlashShot *shot, const struct FM_FlashStill *still);

#endif
