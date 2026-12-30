/* X-Processor Pro capture-sequence provider (xt20-211), the counterpart of
 * the EXR II provider in ../../../exr2.
 *
 * A picture is told as exposed when its main still reaches the JPEG chain
 * (FM_StillReached, lib/still-passes), and saved when stock finishes its
 * record, after its file is on the SD card. A RAW-only shot has no JPEG chain
 * and is told as exposed at that same moment. A record that stock or a mod
 * canceled (XPP_RECORD_CANCEL_OFFSET) writes no file and is not a picture.
 *
 * Pressing the shutter queues the stock key codes (S1 7, S2 8; XPP_KEY_S1
 * / XPP_KEY_S2 in the target header) on the UI priority queue
 * (ui_queue_priority_event, ledger-confirmed: up to 19 events, popped
 * before ui_next_event and routed through the UI loop). snap-focus's
 * XPP instant-AF forwarding uses the same queue with flags 0 for a press
 * and 0x800 for a release. lib/menu's own key injection is not used: it
 * only delivers while the REC menu is up. */
#include "x70mod.h"
#include "fm_camera_state.h"
#include "fm_focus.h"
#include "fm_still_run_events.h"
#include "x70_menu.h"
#include "../../../include/target/fm_capture_sequence_provider.h"

#define KEY_S1 7u
#define KEY_S2 8u
#define KEY_RELEASE_FLAGS 0x800u
#define REC_LIVE 4u                 /* ui_c_rec_state: live view */
#define REC_LIVE_MAGNIFIED 5u
#define RECORD_REQUEST(index) ((2u << 24) | ((unsigned int)(index) << 16))
#define REQUEST_BURST 3             /* a CONTINUOUS or bracket capture */
#define REQUEST_SINGLE 13           /* a single picture, from the full press until its record is finished */

extern volatile unsigned short ui_c_rec_state;
extern int ui_update_record_release_eligibility(int policy);
extern unsigned int ui_category_code_bit_is_set(unsigned int code);
extern void ui_queue_priority_event(unsigned int code, unsigned int argument, unsigned short flags);

/* Debug/tests: pictures this provider reported saved. */
X70_SHARED volatile unsigned int FM_CaptureSequence_xppStills;

/* The JPEG chain has told the picture whose record stock finishes next. */
static X70_SHARED volatile bool told;
static void still_frame(const struct FM_StillReached *still)
{
    (void)still;
    told = true;
    FM_CaptureSequence_exposed();
}
FM_ON(FM_StillReached, still_frame);

/* Storage side: (slot, mode). The record is stock's until the call returns. */
extern const volatile unsigned char *record_of_slot(unsigned int slot);
extern int still_record_finish(unsigned int slot, unsigned int mode);
static int finish(unsigned int slot, unsigned int mode)
{
    const volatile unsigned char *record = record_of_slot(slot);
    const bool canceled = !record || record[XPP_RECORD_CANCEL_OFFSET];
    const int result = FM_STOCK(still_record_finish)(slot, mode);
    const bool exposed = told;
    told = false;
    if (canceled) return result;
    if (!exposed) FM_CaptureSequence_exposed();
    ++FM_CaptureSequence_xppStills;
    FM_CaptureSequence_saved();
    return result;
}
FM_HOOK_ENTRY(still_record_finish, finish);

/* Stock's record requests, as the EXR II part reads them: its capture policy
 * refuses a picture while any of these is held, the captures' own two aside.
 * Live view alone does not tell: it is back before the picture's file is
 * written, while the picture's request is still held. */
static bool requests_held(void)
{
    static const unsigned char requests[] = {1, REQUEST_BURST, 4, 5, 6, 7, 8, 9, 10, 11, 12, REQUEST_SINGLE, 14, 15, 22, 23};
    for (unsigned int i = 0; i < sizeof requests; ++i)
        if (ui_category_code_bit_is_set(RECORD_REQUEST(requests[i]))) return true;
    return false;
}

bool FM_CaptureSequenceProvider_atRest(void)
{
    const unsigned int state = ui_c_rec_state;
    return (state == REC_LIVE || state == REC_LIVE_MAGNIFIED) && FM_CameraState_recIdle() && !requests_held() &&
           !FM_Focus_isMoving() && (!FM_Focus_isManual() || ui_update_record_release_eligibility(0));
}

bool FM_CaptureSequenceProvider_shootingDisplay(void)
{
    int (*presenter)(void) = x70_menu_presenter_open;
    return x70_menu_rec_without_active_menu() && !(presenter && presenter());
}

/* After the shutter keys, which are on the queue stock empties first. */
int FM_CaptureSequenceProvider_post(void (*run)(void)) { return x70_menu_post(run); }

bool FM_CaptureSequenceProvider_press(void)
{
    ui_queue_priority_event(KEY_S1, 0, 0);
    ui_queue_priority_event(KEY_S2, 0, 0);
    return true;
}

void FM_CaptureSequenceProvider_release(void)
{
    ui_queue_priority_event(KEY_S2, 0, KEY_RELEASE_FLAGS);
    ui_queue_priority_event(KEY_S1, 0, KEY_RELEASE_FLAGS);
}
