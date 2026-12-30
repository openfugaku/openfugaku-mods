#ifndef DISPOSABLE_KEYS_H
#define DISPOSABLE_KEYS_H

#include "roll.h"

/* What a key does while a roll is in progress, from the roll and the display
 * the key was pressed on. No camera here: session.c names the keys, and acts
 * on the answer. */
enum roll_key {
    ROLL_KEY_OTHER,
    ROLL_KEY_PLAY,
    ROLL_KEY_BACK,          /* DISP/BACK: held, it leaves the roll */
    ROLL_KEY_SHUTTER,       /* the full press */
    ROLL_KEY_DIAL_LEFT,     /* the dial that winds, a detent each way */
    ROLL_KEY_DIAL_RIGHT,
};
enum roll_key_phase { ROLL_KEY_PRESS, ROLL_KEY_REPEAT, ROLL_KEY_RELEASE };

enum roll_notice {
    NOTICE_NONE, NOTICE_BLOCKED, NOTICE_COMPLETE, NOTICE_PAUSED, NOTICE_WIND, NOTICE_DRIVE,
};

struct roll_scene {
    bool shooting;          /* shooting mode, a menu over it or not */
    bool menu;              /* a menu is open */
    bool playback;
    bool series;            /* one press takes several pictures: DRIVE is not on STILL IMAGE */
    bool unread;            /* the SD card's roll is not read yet */
};

/* The keys taken until their release. */
struct roll_keys { unsigned int taken; };

struct roll_key_answer {
    bool take;              /* stock does not get the event */
    enum roll_notice notice;
    bool changed;           /* the roll changed in a way that is saved */
    bool hold_begins, hold_ends;    /* DISP/BACK: the press that may leave the roll */
    bool shot_pending;      /* a full press went to the camera and WIND waits for its picture */
    bool clicked;           /* a wind click: the next must follow within a short time */
};

/* - PLAYBACK would show the roll's pictures: its press and release are taken
 *   while the roll runs, also while the SD card's roll is unread. Playback
 *   already open is left alone, so it can always be left.
 * - DISP/BACK stays stock's; only its hold on the shooting display is told.
 * - With WIND, a full press waits until the dial advanced the film, and is
 *   refused while one press takes several pictures: one wind, one picture. */
struct roll_key_answer roll_key(struct roll *roll, struct roll_keys *keys, enum roll_key key,
                                enum roll_key_phase phase, const struct roll_scene *scene);

#endif
