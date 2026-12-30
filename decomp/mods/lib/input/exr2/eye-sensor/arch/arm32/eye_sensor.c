/* The X30's eye sensor task posts the
 * KEY_EYE_SENSOR key (0x32) through the stock key path (key_release_event)
 * the first time one 100 ms sample sees a reflection, and its release (0xb2)
 * the first time one does not. Stock switches LCD -> EVF on that one sample,
 * so bright sky or a quick swing flips the display. Here the press is held
 * back; the release before the delay drops both. Once the delay has passed
 * with no release, the press goes to stock through the same key path. A
 * release after that passes straight through. Other keys, VIEW MODE among
 * them, are never touched. A delay of 0 passes every eye key like stock. */
#include "x70mod.h"
#include "fm_work.h"
#include "../../../../include/fm_input.h"
#include "../../../../include/fm_input_eye.h"

extern int key_release_event(unsigned int code);

enum { EYE_KEY = 0x32 };

/* IDLE: stock has no eye. WAITING: an eye press is held, its work is due.
 * SENDING: the delay passed; our press is queued to stock. DROPPING: the eye
 * left while our press was queued; that press is dropped when it arrives.
 * PRESENT: stock has the eye. The key filter runs on the UI task and the work
 * on the timer task: WAITING is left by one compare-and-swap, so one of them
 * decides. */
enum { IDLE, WAITING, SENDING, DROPPING, PRESENT };
X70_SHARED volatile unsigned int FM_InputEye_state;
/* Walkthrough evidence: eye presses seen from the sensor, presses held back,
 * presses sent on to stock after the delay, held presses dropped by an early
 * release, and releases passed to stock. */
X70_SHARED unsigned int FM_InputEye_presses, FM_InputEye_held, FM_InputEye_sent,
    FM_InputEye_dropped, FM_InputEye_releases;
static FM_InputEyeDelay delay_query;

static void send(void)
{
    if (!__sync_bool_compare_and_swap(&FM_InputEye_state, WAITING, SENDING)) return;
    ++FM_InputEye_sent;
    if (key_release_event(EYE_KEY)) FM_InputEye_state = IDLE;
}
FM_WORK_DEFINE(send_work, send, FM_PHASE_MAIN);

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int delay;
    (void)operation;
    if (code != EYE_KEY) return 0;
    if (phase == FM_INPUT_KEY_PRESS) {
        switch (FM_InputEye_state) {
        case SENDING:
            FM_InputEye_state = PRESENT;
            return 0;
        case DROPPING:
            FM_InputEye_state = IDLE;
            return 1;
        }
        ++FM_InputEye_presses;
        delay = delay_query();
        FM_InputEye_state = delay ? WAITING : PRESENT;
        if (!delay) return 0;
        if (FM_Work_scheduleAfter(&send_work, delay) < 0) {
            FM_InputEye_state = PRESENT;
            return 0;
        }
        ++FM_InputEye_held;
        return 1;
    }
    if (phase != FM_INPUT_KEY_RELEASE) return FM_InputEye_state == WAITING;
    if (__sync_bool_compare_and_swap(&FM_InputEye_state, WAITING, IDLE)) {
        FM_Work_cancel(&send_work);
        ++FM_InputEye_dropped;
        return 1;
    }
    if (FM_InputEye_state == SENDING) {
        ++FM_InputEye_dropped;
        FM_InputEye_state = DROPPING;
        return 1;
    }
    FM_InputEye_state = IDLE;
    ++FM_InputEye_releases;
    return 0;
}

void FM_Input_eyeHold(FM_InputEyeDelay milliseconds)
{
    delay_query = milliseconds;
    (void)FM_Input_keyFilterRegister(filter);
}
