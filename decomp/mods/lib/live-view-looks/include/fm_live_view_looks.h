#ifndef FM_LIVE_VIEW_LOOKS_H
#define FM_LIVE_VIEW_LOOKS_H

#include "fm_event.h"

/* Start rendering the look in effect in software over live view. The
 * provider processes each completed live-view frame onto its own planes and
 * shows them in place of stock's; it asks the look's owner (lib/luts) for the
 * table each frame uses. Safe to call again; it starts once. */
void FM_LiveViewLooks_start(void);

/* The live editor's look over the picture, copied; 0: none. On the UI task. */
struct FM_FilmGrade;
void FM_LiveEffects_setLook(const struct FM_FilmGrade *look);

/* A look owner's setting changed: wake the live-effects composer. */
FM_NOTICE_EVENT(FM_LiveViewLookChanged, FM_EVENT_TASK, "look owner's setting change", 0, 0);

/* A look owner fills its own fields; the emitter zeroes the flags first. */
struct x70_chrome_config;
struct x70_tone_settings;
struct FM_LiveViewLookAsked {
    struct x70_chrome_config *chrome;
    unsigned int *chrome_key;
    int *has_chrome;
    struct x70_tone_settings *tone;
    int *tone_mono;
    unsigned int *tone_key;
    int *has_tone;
};
FM_EVENT(FM_LiveViewLookAsked, FM_EVENT_TASK, "live-effects work", 0, 0);

#endif
