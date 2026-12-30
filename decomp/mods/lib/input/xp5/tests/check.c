/* The X-Processor 5 key part on the host, with the real filter chain of
 * lib/input: what a UI message decodes to, where each phase of a key goes,
 * and the body's key roles. Messages are written as stock posts them: the
 * UI code, plus 0x400 for a repeat and 0x800 for the release. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fm_input.h"
#include "fm_input_keys.h"
#include "keys.h"
#include "target/fm_input_provider.h"

enum { OK = 0x01, BACK = 0x09, UP = 0x3c, REAR_LEFT = 0x26, AE_LOCK = 0x2027, REPEAT = 0x400,
       RELEASE = 0x800 };

/* States of the body in stock's key table: the eye sensor and the HDMI
 * cable (the stub's UI_KEY_STATES name both) and a dial position. 0x19 is
 * in the stub's list and not in this table. */
enum { EYE = 0x2d, HDMI = 0x14, DIAL_POSITION = 0x3025, NOT_IN_TABLE = 0x19 };
/* A row above the key codes (the X-E5's external flash changed state), and
 * the power switch's code, which stock translates before its table: OFF is
 * its release. */
enum { FLASH_CHANGE = 0x802c, POWER = 0x06 };

/* Stock's key table of the check: the physical key, its UI code, a flag. */
const uint32_t check_key_table[] = {
    95, OK, 0, 96, BACK, 0, 103, UP, 0, 106, REAR_LEFT, 0, 94, AE_LOCK, 0, 97, 0x44, 0, 93, 0x2c, 1,
    268, EYE, 0, 3, HDMI, 0, 62, DIAL_POSITION, 1, 0x10f, FLASH_CHANGE, 0,
};
const unsigned int check_key_table_rows = sizeof check_key_table / sizeof check_key_table[0] / 3;
/* The code a mod posts a function to the UI task with: no control posts it. */
enum { POSTED = 0x53f5, NOTICE = 0x4022 };

/* Stock's inactivity timer: its handle (zero: no timer runs) and its
 * restart, which counts. */
uint32_t check_idle_timer;
static unsigned int restarts;
void check_idle_restart(void) { ++restarts; }

unsigned int FM_Input_providerEnter(void) { return 0; }
void FM_Input_providerLeave(unsigned int token) { (void)token; }

/* The mod under test: takes every key while active, and BACK's press turns
 * it off. It records what it was shown. */
static int active;
static unsigned int seen_code[64], seen_phase[64], seen_argument[64], seen;

static int filter(unsigned int code, unsigned int argument, unsigned int phase)
{
    if (seen < 64) {
        seen_code[seen] = code;
        seen_phase[seen] = phase;
        seen_argument[seen] = argument;
    }
    ++seen;
    if (!active)
        return 0;
    if (code == BACK && phase == FM_INPUT_KEY_PRESS)
        active = 0;
    return 1;
}

static int expect(const char *name, int condition)
{
    if (!condition)
        printf("FAIL %s\n", name);
    return condition;
}

static int last(unsigned int code, unsigned int phase)
{
    return seen && seen <= 64 && seen_code[seen - 1] == code && seen_phase[seen - 1] == phase;
}

int main(void)
{
    struct FM_InputXp5Held held;
    const struct FM_InputKeyDelivery *stats = FM_Input_keyDelivery();
    unsigned int code = 0, phase = 0;
    int ok = 1, index;

    /* Decoding. */
    ok &= expect("a press", FM_InputXp5_decode(OK, &code, &phase) && code == OK &&
                 phase == FM_INPUT_KEY_PRESS);
    ok &= expect("a repeat", FM_InputXp5_decode(UP | REPEAT, &code, &phase) && code == UP &&
                 phase == FM_INPUT_KEY_REPEAT);
    ok &= expect("a release", FM_InputXp5_decode(UP | RELEASE, &code, &phase) && code == UP &&
                 phase == FM_INPUT_KEY_RELEASE);
    ok &= expect("both bits are a release",
                 FM_InputXp5_decode(UP | REPEAT | RELEASE, &code, &phase) && code == UP &&
                 phase == FM_INPUT_KEY_RELEASE);
    ok &= expect("a high key code", FM_InputXp5_decode(AE_LOCK | RELEASE, &code, &phase) &&
                 code == AE_LOCK && phase == FM_INPUT_KEY_RELEASE);
    ok &= expect("the last key code", FM_InputXp5_decode(0x53ff, &code, &phase) && code == 0x53ff);
    ok &= expect("the top of the key range", FM_InputXp5_decode(0x5fff, &code, &phase) &&
                 code == 0x53ff && phase == FM_INPUT_KEY_RELEASE);
    ok &= expect("stock's other messages are not keys",
                 !FM_InputXp5_decode(0x6000, &code, &phase) &&
                 !FM_InputXp5_decode(0x804a, &code, &phase) &&
                 !FM_InputXp5_decode(0x14777, &code, &phase));

    /* Routing, on a table of its own. */
    memset(&held, 0, sizeof held);
    ok &= expect("a passed press passes", !FM_InputXp5_route(&held, UP, FM_INPUT_KEY_PRESS, 0));
    ok &= expect("its repeat passes even when taken",
                 !FM_InputXp5_route(&held, UP, FM_INPUT_KEY_REPEAT, 1));
    ok &= expect("its release passes even when taken",
                 !FM_InputXp5_route(&held, UP, FM_INPUT_KEY_RELEASE, 1));
    ok &= expect("a taken press is kept", FM_InputXp5_route(&held, UP, FM_INPUT_KEY_PRESS, 1) &&
                 FM_InputXp5_held(&held, UP));
    ok &= expect("its repeat is kept even when not taken",
                 FM_InputXp5_route(&held, UP, FM_INPUT_KEY_REPEAT, 0));
    ok &= expect("its release is kept even when not taken",
                 FM_InputXp5_route(&held, UP, FM_INPUT_KEY_RELEASE, 0) &&
                 !FM_InputXp5_held(&held, UP));
    ok &= expect("a second release passes", !FM_InputXp5_route(&held, UP, FM_INPUT_KEY_RELEASE, 0));
    ok &= expect("a release with no press passes",
                 !FM_InputXp5_route(&held, OK, FM_INPUT_KEY_RELEASE, 1));
    /* A dial turn is a press with no release: the next one starts again. */
    ok &= expect("a taken turn", FM_InputXp5_route(&held, REAR_LEFT, FM_INPUT_KEY_PRESS, 1));
    ok &= expect("a passed turn after it", !FM_InputXp5_route(&held, REAR_LEFT, FM_INPUT_KEY_PRESS, 0)
                 && !FM_InputXp5_held(&held, REAR_LEFT));
    ok &= expect("and nothing of it is kept",
                 !FM_InputXp5_route(&held, REAR_LEFT, FM_INPUT_KEY_RELEASE, 0));
    /* Two keys at once are independent. */
    ok &= expect("two held", FM_InputXp5_route(&held, UP, FM_INPUT_KEY_PRESS, 1) &&
                 !FM_InputXp5_route(&held, OK, FM_INPUT_KEY_PRESS, 0) &&
                 FM_InputXp5_route(&held, UP, FM_INPUT_KEY_RELEASE, 0) &&
                 !FM_InputXp5_route(&held, OK, FM_INPUT_KEY_RELEASE, 1));
    /* More presses than the table holds: every later one is still kept, and
     * exactly the forgotten ones leak their release. */
    memset(&held, 0, sizeof held);
    for (index = 0; index < FM_INPUT_XP5_HELD_LIMIT + 2; ++index)
        ok &= expect("a press past the limit is kept",
                     FM_InputXp5_route(&held, 0x100u + (unsigned int)index, FM_INPUT_KEY_PRESS, 1));
    ok &= expect("two were forgotten", held.evicted == 2);
    {
        int kept = 0;
        for (index = 0; index < FM_INPUT_XP5_HELD_LIMIT + 2; ++index)
            kept += FM_InputXp5_route(&held, 0x100u + (unsigned int)index, FM_INPUT_KEY_RELEASE, 0);
        ok &= expect("the rest keep their release", kept == FM_INPUT_XP5_HELD_LIMIT);
    }

    /* After the filters: a passed message is stock's; a kept one leaves
     * stock in its receive unless the wait for the camera side began while
     * the filters ran, and then stock's loop gets a pass with no message. */
    ok &= expect("a passed message passes whatever the loop does",
                 FM_InputXp5_afterFilters(0, 0, 0) == FM_INPUT_XP5_PASS &&
                 FM_InputXp5_afterFilters(0, 0, 1) == FM_INPUT_XP5_PASS &&
                 FM_InputXp5_afterFilters(0, 1, 1) == FM_INPUT_XP5_PASS);
    ok &= expect("a kept message with no wait stays in the receive",
                 FM_InputXp5_afterFilters(1, 0, 0) == FM_INPUT_XP5_KEEP &&
                 FM_InputXp5_state.yields == 0);
    ok &= expect("one kept during a wait that was already there stays too",
                 FM_InputXp5_afterFilters(1, 1, 1) == FM_INPUT_XP5_KEEP &&
                 FM_InputXp5_afterFilters(1, 1, 0) == FM_INPUT_XP5_KEEP &&
                 FM_InputXp5_state.yields == 0);
    ok &= expect("one whose filter began the wait gives the loop its pass",
                 FM_InputXp5_afterFilters(1, 0, 1) == FM_INPUT_XP5_KEEP_AND_YIELD &&
                 FM_InputXp5_state.yields == 1);

    /* The whole path, with the chain. No filter: everything passes. */
    ok &= expect("no filter, a key passes", !FM_InputXp5_deliver(OK, 0) &&
                 !FM_InputXp5_deliver(OK | RELEASE, 0));
    ok &= expect("registers", FM_Input_keyFilterRegister(filter) == 0);

    /* Inactive: the filter sees the key and stock gets it. */
    ok &= expect("inactive press passes", !FM_InputXp5_deliver(UP, 7) && last(UP, FM_INPUT_KEY_PRESS)
                 && seen_argument[seen - 1] == 7);
    ok &= expect("inactive repeat passes", !FM_InputXp5_deliver(UP | REPEAT, 0) &&
                 last(UP, FM_INPUT_KEY_REPEAT));
    /* The mod turns on while the key is down: stock still gets the release
     * of the press it saw, and the filter is told as well. */
    active = 1;
    ok &= expect("a release stock is owed passes", !FM_InputXp5_deliver(UP | RELEASE, 0) &&
                 last(UP, FM_INPUT_KEY_RELEASE) && stats->passed_with_press == 1);

    /* Active: every phase is kept. */
    ok &= expect("active press kept", FM_InputXp5_deliver(UP, 0));
    ok &= expect("active repeat kept", FM_InputXp5_deliver(UP | REPEAT, 0));
    ok &= expect("active release kept", FM_InputXp5_deliver(UP | RELEASE, 0));
    ok &= expect("a turn kept", FM_InputXp5_deliver(REAR_LEFT, 0));
    ok &= expect("a high key kept, press and release", FM_InputXp5_deliver(AE_LOCK, 0) &&
                 FM_InputXp5_deliver(AE_LOCK | RELEASE, 0));
    /* A message above the key codes is a notification: the filters see it
     * whole, once, and it goes to stock even though this filter takes
     * everything; its phase bits are no phase and nothing is held. */
    {
        const unsigned int held = FM_InputXp5_heldPresses();
        ok &= expect("a notification is seen and passes", !FM_InputXp5_deliver(0x804a, 7) &&
                     last(0x804a, FM_INPUT_KEY_PRESS));
        ok &= expect("with its bits whole", !FM_InputXp5_deliver(0x8c2d, 0) &&
                     last(0x8c2d, FM_INPUT_KEY_PRESS));
        ok &= expect("and is never held", FM_InputXp5_heldPresses() == held);
    }

    /* A kept key restarts stock's inactivity timer as a key stock reads
     * would: every phase, the dials' turns too, and only while stock runs
     * the timer. A notification and a state of the body are stock's. */
    {
        const unsigned int before = restarts, activity = FM_InputXp5_state.kept_activity;
        check_idle_timer = 0;
        ok &= expect("no timer: a kept key starts none", FM_InputXp5_deliver(UP, 0) &&
                     FM_InputXp5_deliver(UP | RELEASE, 0) && restarts == before &&
                     FM_InputXp5_state.kept_activity == activity + 2);
        check_idle_timer = 0x00192e44;
        ok &= expect("a kept press, repeat and release restart it",
                     FM_InputXp5_deliver(UP, 0) && FM_InputXp5_deliver(UP | REPEAT, 0) &&
                     FM_InputXp5_deliver(UP | RELEASE, 0) && restarts == before + 3);
        ok &= expect("a kept dial turn restarts it", FM_InputXp5_deliver(REAR_LEFT, 0) &&
                     restarts == before + 4);
        ok &= expect("a notification does not", !FM_InputXp5_deliver(0x804a, 0) &&
                     restarts == before + 4);
        ok &= expect("the eye sensor goes on to stock and does not",
                     !FM_InputXp5_deliver(EYE, 0) && !FM_InputXp5_deliver(EYE | RELEASE, 0) &&
                     restarts == before + 4);
        ok &= expect("counted", FM_InputXp5_state.idle_restarts == 4);
    }

    /* BACK's press turns the mod off: its release is kept although the
     * filter no longer takes it, and the next key is stock's again. */
    ok &= expect("the closing press is kept", FM_InputXp5_deliver(BACK, 0) && !active);
    ok &= expect("its repeat is kept", FM_InputXp5_deliver(BACK | REPEAT, 0));
    ok &= expect("its release is kept", FM_InputXp5_deliver(BACK | RELEASE, 0) &&
                 last(BACK, FM_INPUT_KEY_RELEASE) && stats->kept_with_press == 2);
    {
        const unsigned int before = restarts;
        ok &= expect("then stock has the keys", !FM_InputXp5_deliver(OK, 0) &&
                     !FM_InputXp5_deliver(OK | RELEASE, 0) && !FM_InputXp5_deliver(BACK, 0) &&
                     !FM_InputXp5_deliver(BACK | RELEASE, 0));
        ok &= expect("and restarts its timer itself", restarts == before);
    }
    /* The turn taken above left nothing behind. */
    ok &= expect("a turn passes", !FM_InputXp5_deliver(REAR_LEFT, 0));

    ok &= expect("counts", stats->messages == 30 && stats->keys == 27 &&
                 stats->kept + stats->passed == stats->keys && stats->kept == 15 &&
                 stats->forgotten == 0);

    /* A code no control of the body posts has no lifetime: it goes where
     * the filters say and leaves no held press behind, however many come. */
    ok &= expect("the table's codes are keys", FM_InputXp5_isKey(OK) && FM_InputXp5_isKey(AE_LOCK)
                 && FM_InputXp5_isKey(0x2c) && !FM_InputXp5_isKey(POSTED) &&
                 !FM_InputXp5_isKey(NOTICE) && !FM_InputXp5_isKey(95) && !FM_InputXp5_isKey(0));
    ok &= expect("nothing is held", FM_InputXp5_heldPresses() == 0);
    ok &= expect("an untaken posted code passes", !FM_InputXp5_deliver(POSTED, 1) &&
                 last(POSTED, FM_INPUT_KEY_PRESS) && seen_argument[seen - 1] == 1);
    active = 1;
    ok &= expect("a taken posted code is kept", FM_InputXp5_deliver(POSTED, 1));
    ok &= expect("and holds no press", FM_InputXp5_heldPresses() == 0);
    for (index = 0; index < FM_INPUT_XP5_HELD_LIMIT + 4; ++index)
        ok &= expect("many taken codes that are no keys",
                     FM_InputXp5_deliver(0x4100u + (unsigned int)index, 0));
    ok &= expect("hold and forget nothing", FM_InputXp5_heldPresses() == 0 &&
                 stats->forgotten == 0);
    ok &= expect("a taken phase of such a code is kept too",
                 FM_InputXp5_deliver(NOTICE | RELEASE, 0) && last(NOTICE, FM_INPUT_KEY_RELEASE));
    ok &= expect("a key still holds its press", FM_InputXp5_deliver(UP, 0) &&
                 FM_InputXp5_heldPresses() == 1);
    ok &= expect("a posted code between press and release changes nothing",
                 FM_InputXp5_deliver(POSTED, 1) && FM_InputXp5_heldPresses() == 1);
    active = 0;
    ok &= expect("until its release", FM_InputXp5_deliver(UP | RELEASE, 0) &&
                 FM_InputXp5_heldPresses() == 0);
    ok &= expect("an untaken phase of a code that is no key passes",
                 !FM_InputXp5_deliver(NOTICE | RELEASE, 0));
    ok &= expect("counts with the other codes", stats->kept + stats->passed == stats->keys &&
                 stats->forgotten == 0);

    /* A state of the body is stock's whatever the filters answer: stock
     * keeps its own record of it and acts on the change. A page that takes
     * every key is open (active), the eye comes to the viewfinder, leaves
     * and comes back; a cable goes in; a dial is turned. */
    {
        const unsigned int kept = stats->kept, passed = stats->passed,
                           with_press = stats->passed_with_press;
        ok &= expect("which codes are states", FM_InputXp5_isState(EYE) &&
                     FM_InputXp5_isState(HDMI) && FM_InputXp5_isState(DIAL_POSITION) &&
                     !FM_InputXp5_isState(OK) && !FM_InputXp5_isState(UP) &&
                     !FM_InputXp5_isState(AE_LOCK) && !FM_InputXp5_isState(0x2c));
        ok &= expect("a code outside stock's table is no state",
                     !FM_InputXp5_isState(NOT_IN_TABLE) && !FM_InputXp5_isState(POSTED) &&
                     !FM_InputXp5_isState(NOTICE) && !FM_InputXp5_isState(0x3026));
        active = 1;
        ok &= expect("the eye at the viewfinder passes a filter that takes it",
                     !FM_InputXp5_deliver(EYE, 0) && last(EYE, FM_INPUT_KEY_PRESS));
        ok &= expect("and holds no press", FM_InputXp5_heldPresses() == 0);
        ok &= expect("the eye leaving passes", !FM_InputXp5_deliver(EYE | RELEASE, 0) &&
                     last(EYE, FM_INPUT_KEY_RELEASE));
        ok &= expect("the eye coming back passes", !FM_InputXp5_deliver(EYE, 0) &&
                     last(EYE, FM_INPUT_KEY_PRESS));
        ok &= expect("a cable passes, in and out", !FM_InputXp5_deliver(HDMI, 0) &&
                     !FM_InputXp5_deliver(HDMI | RELEASE, 0));
        ok &= expect("a dial position passes", !FM_InputXp5_deliver(DIAL_POSITION, 0) &&
                     last(DIAL_POSITION, FM_INPUT_KEY_PRESS));
        ok &= expect("a key between them is still the filter's", FM_InputXp5_deliver(OK, 0) &&
                     FM_InputXp5_deliver(OK | RELEASE, 0));
        ok &= expect("a code of the list that stock's table lacks goes where the filters say",
                     FM_InputXp5_deliver(NOT_IN_TABLE, 0));
        active = 0;
        ok &= expect("with no page they pass as before", !FM_InputXp5_deliver(EYE | RELEASE, 0) &&
                     !FM_InputXp5_deliver(EYE, 0) && !FM_InputXp5_deliver(DIAL_POSITION, 0));
        ok &= expect("counts of the states", stats->kept == kept + 3 &&
                     stats->passed == passed + 9 && stats->passed_with_press == with_press &&
                     stats->kept + stats->passed == stats->keys && FM_InputXp5_heldPresses() == 0);
    }

    /* What each code is, for a page that keeps the body's keys: the
     * table's keys, those without a role too (AE-L); the states; and every
     * code that is no row or is above the key codes is a one-shot message,
     * the power switch's among them. */
    ok &= expect("keys", FM_Input_codeKind(OK) == FM_INPUT_CODE_KEY &&
                 FM_Input_codeKind(UP) == FM_INPUT_CODE_KEY &&
                 FM_Input_codeKind(AE_LOCK) == FM_INPUT_CODE_KEY &&
                 FM_Input_codeKind(0x44) == FM_INPUT_CODE_KEY);
    ok &= expect("states", FM_Input_codeKind(EYE) == FM_INPUT_CODE_STATE &&
                 FM_Input_codeKind(HDMI) == FM_INPUT_CODE_STATE &&
                 FM_Input_codeKind(DIAL_POSITION) == FM_INPUT_CODE_STATE);
    ok &= expect("one-shot messages", FM_Input_codeKind(POWER) == FM_INPUT_CODE_OTHER &&
                 FM_Input_codeKind(POSTED) == FM_INPUT_CODE_OTHER &&
                 FM_Input_codeKind(NOTICE) == FM_INPUT_CODE_OTHER &&
                 FM_Input_codeKind(NOT_IN_TABLE) == FM_INPUT_CODE_OTHER &&
                 FM_Input_codeKind(FLASH_CHANGE) == FM_INPUT_CODE_OTHER &&
                 FM_Input_codeKind(0) == FM_INPUT_CODE_OTHER);
    /* The chain gives a key above the old notification line a lifetime,
     * and none to a state or a one-shot message. */
    active = 1;
    ok &= expect("AE-L is held by the chain", FM_InputXp5_deliver(AE_LOCK, 0) &&
                 FM_Input_keyHeld(AE_LOCK) && FM_InputXp5_heldPresses() == 1);
    ok &= expect("its release is kept and ends it", FM_InputXp5_deliver(AE_LOCK | RELEASE, 0) &&
                 !FM_Input_keyHeld(AE_LOCK) && FM_InputXp5_heldPresses() == 0);
    ok &= expect("the power switch is never held", !FM_InputXp5_deliver(POWER | RELEASE, 0) ||
                 !FM_Input_keyHeld(POWER));
    (void)FM_InputXp5_deliver(POWER, 0);
    ok &= expect("not even after its press", !FM_Input_keyHeld(POWER) &&
                 FM_InputXp5_heldPresses() == 0);
    (void)FM_InputXp5_deliver(EYE, 0);
    ok &= expect("nor a state", !FM_Input_keyHeld(EYE) && FM_InputXp5_heldPresses() == 0);
    active = 0;
    (void)FM_InputXp5_deliver(EYE | RELEASE, 0);

    /* Roles. */
    ok &= expect("MENU/OK", FM_Input_keyRole(OK) == FM_InputKey_MENU_OK);
    ok &= expect("DISP/BACK", FM_Input_keyRole(BACK) == FM_InputKey_DISP_BACK);
    ok &= expect("stick", FM_Input_keyRole(0x3c) == FM_InputKey_UP &&
                 FM_Input_keyRole(0x3e) == FM_InputKey_RIGHT &&
                 FM_Input_keyRole(0x40) == FM_InputKey_DOWN &&
                 FM_Input_keyRole(0x42) == FM_InputKey_LEFT &&
                 FM_Input_keyRole(0x44) == FM_InputKey_STICK_PUSH);
    ok &= expect("a diagonal has no role", FM_Input_keyRole(0x3d) == FM_InputKey_NONE);
    ok &= expect("dials", FM_Input_keyRole(0x26) == FM_InputKey_REAR_DIAL_LEFT &&
                 FM_Input_keyRole(0x27) == FM_InputKey_REAR_DIAL_RIGHT &&
                 FM_Input_keyRole(0x25) == FM_InputKey_REAR_DIAL_PUSH &&
                 FM_Input_keyRole(0x46) == FM_InputKey_FRONT_DIAL_LEFT &&
                 FM_Input_keyRole(0x47) == FM_InputKey_FRONT_DIAL_RIGHT &&
                 FM_Input_keyRole(0x45) == FM_InputKey_FRONT_DIAL_PUSH);
    ok &= expect("Q, PLAY, shutter", FM_Input_keyRole(0x2c) == FM_InputKey_Q &&
                 FM_Input_keyRole(0x0a) == FM_InputKey_PLAY &&
                 FM_Input_keyRole(0x07) == FM_InputKey_SHUTTER_HALF);
    ok &= expect("code 0 has no role", FM_Input_keyRole(0) == FM_InputKey_NONE);
    for (index = FM_InputKey_NONE + 1; index < FM_InputKey_COUNT; ++index)
        ok &= expect("every located role has a code that maps back",
                     index == FM_InputKey_SHUTTER_FULL ? FM_Input_keyCode((enum FM_InputKey)index) == 0 :
                     FM_Input_keyRole(FM_Input_keyCode((enum FM_InputKey)index)) == (enum FM_InputKey)index);
    ok &= expect("no code for no role", FM_Input_keyCode(FM_InputKey_NONE) == 0 &&
                 FM_Input_keyCode(FM_InputKey_COUNT) == 0);
    return ok ? 0 : 1;
}
