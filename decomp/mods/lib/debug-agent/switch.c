#include "switch.h"

#include <string.h>

#include "agent.h"
#include "files.h"
#include "fm_debug_platform.h"
#include "log.h"

#define SWITCH_PATH FM_DEBUG_FOLDER "XH2WIFI.SW"
#define SAVE_TRIES 3u
#define SAVE_PAUSE_TICKS (1u * FM_DEBUG_TICKS_PER_SECOND)
#define EYE_SENSOR 0x2du
#define EYE_TICKS (10u * FM_DEBUG_TICKS_PER_SECOND) /* as the af-tune payload waits with its files */

static const char on_text[] = "on\n", off_text[] = "off\n";

static struct {
    uint32_t on, offs, settings; /* shared words */
    /* The UI task's: */
    int wanted;                  /* what was chosen last */
    int saved;                   /* what the SD card has, or -1 when that is not known */
    uint32_t tries_left, next_try;
    uint32_t eye_ticks;
    int eye_moved;
} state;

/* 1, or 0 for off and for no file; -1 when that is not known. */
static int read_file(void)
{
    char text[sizeof(on_text)]; /* one more than "on" has, to notice a longer file */
    uint32_t count = 0;
    const int status = FM_DebugPlatform_fileRead(SWITCH_PATH, 0, text, sizeof(text), &count);

    if (status == FM_DEBUG_FILE_ERROR)
        return -1;
    return status == FM_DEBUG_FILE_OK && count == sizeof(on_text) - 1u && memcmp(text, on_text, count) == 0;
}

void FM_DebugSwitch_load(void)
{
    state.saved = read_file();
    state.wanted = state.saved == 1;
    FM_DebugShared_set(&state.on, (uint32_t)state.wanted);
    FM_DebugLog_text(state.wanted ? "Wi-Fi debugging is on" : "Wi-Fi debugging is off");
}

void FM_DebugSwitch_event(uint32_t id, uint32_t ticks)
{
    if (id == EYE_SENSOR)
        state.eye_moved = 1, state.eye_ticks = ticks;
}

int FM_DebugSwitch_shown(void)
{
    return state.tries_left ? state.wanted : state.saved != 0;
}

int FM_DebugSwitch_on(void)
{
    return FM_DebugShared_get(&state.on) != 0;
}

uint32_t FM_DebugSwitch_offs(void)
{
    return FM_DebugShared_get(&state.offs);
}

uint32_t FM_DebugSwitch_settings(void)
{
    return FM_DebugShared_get(&state.settings);
}

static void apply(int on)
{
    FM_DebugShared_set(&state.on, (uint32_t)on);
    if (!on)
        FM_DebugShared_set(&state.offs, state.offs + 1u);
    FM_DebugShared_set(&state.settings, state.settings + 1u);
}

void FM_DebugSwitch_set(int on)
{
    state.wanted = on != 0;
    apply(state.wanted);
    state.tries_left = SAVE_TRIES;
    state.next_try = FM_DebugPlatform_ticks();
    FM_DebugLog_text(on ? "Wi-Fi debugging switched on" : "Wi-Fi debugging switched off");
}

/* Here and not in the worker, which a join can keep for over a minute: off has to be
 * on the SD card before the camera is switched off. */
void FM_DebugSwitch_save(uint32_t ticks)
{
    const char *text = state.wanted ? on_text : off_text;

    if (state.eye_moved && (int32_t)(ticks - state.eye_ticks - EYE_TICKS) >= 0)
        state.eye_moved = 0;
    if (!state.tries_left || FM_DebugFiles_poweringOff() || state.eye_moved ||
        (int32_t)(ticks - state.next_try) < 0)
        return;
    state.next_try = ticks + SAVE_PAUSE_TICKS;
    --state.tries_left;
    (void)FM_DebugFiles_write(SWITCH_PATH, text, (uint32_t)strlen(text));
    state.saved = read_file();
    if (state.saved == state.wanted) {
        state.tries_left = 0;
    } else if (!state.tries_left) {
        FM_DebugLog_text("the SD card did not take the switch");
        if (!state.wanted)
            return;
        state.wanted = 0;
        apply(0);
        if (state.saved)
            state.tries_left = SAVE_TRIES; /* on may be there, for the next start */
    }
}
