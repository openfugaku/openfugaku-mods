#include "x70mod.h"
#include "fm_camera_state.h"
#include "fm_focus.h"
#include "storage/service/storage_file_state.h"
#include "x70_menu.h"
#include "../../../include/target/fm_capture_sequence_provider.h"

#define RECORD_REQUEST(index) ((2u << 24) | ((unsigned int)(index) << 16))
#define REQUEST_BURST 3             /* a CONTINUOUS or bracket capture */
#define REQUEST_MOVIE 9             /* a movie, while it is being recorded */
#define REQUEST_SINGLE 14           /* a single picture, from the full press until its file is written */
#define NOTICE_EXPOSURE_BEGINS 0x83b
#define REC_MACHINE 70              /* C_REC among stock's UI state machines, and its live view */
#define REC_LIVE 4
#define REC_LIVE_MAGNIFIED 5

extern volatile unsigned short record_transition_state[];   /* the state of each machine */
extern int ui_send_event(unsigned int code, unsigned int argument);
extern int ui_update_record_release_eligibility(int);
extern unsigned int ui_category_code_bit_is_set(unsigned int code);
extern void storage_file_update_numbering_after_step(unsigned int index);
extern int storage_file_complete_step(void *message);
extern int storage_file_complete_step_async(void *message);
extern int record_route_memory_message(int notification, int argument);
extern int record_post_notification(int notification, int argument);

static bool held(unsigned int request) { return ui_category_code_bit_is_set(RECORD_REQUEST(request)) != 0; }

/* The record task tells the UI that a single picture's exposure begins with
 * 0x83b, the third record_post_notification call of
 * record_route_memory_message (X-E2S 1.11 0x01185efc). Stock's capture script
 * posts it once for every picture. Its end (0x83d) is no use here: with IMAGE
 * DISP. on, a picture's file can be numbered before it. A CONTINUOUS burst
 * posts neither. */
static int exposure_begins(int notification, int argument)
{
    if (notification == NOTICE_EXPOSURE_BEGINS) FM_CaptureSequence_exposed();
    return record_post_notification(notification, argument);
}
FM_HOOK_CALL(record_route_memory_message, record_post_notification, 3, exposure_begins, FM_PHASE_MAIN);

/* The stock file count advances once per file number (measured on an
 * X-E2S as the sign that a save is done), for every new file in the
 * photo folder: also one a mod saves or one written over USB. Those come
 * without a capture request, which stock holds until a picture's file is
 * written. A JPEG written over USB at FOCUS BKT's prompt once counted as a
 * series' first frame, and the camera took the other four by itself. */
static void numbered(unsigned int index)
{
    const unsigned int before = storage_file_context_slot.context->directory_state.file_count;
    storage_file_update_numbering_after_step(index);
    if (storage_file_context_slot.context->directory_state.file_count != before &&
        (held(REQUEST_SINGLE) || held(REQUEST_BURST)))
        FM_CaptureSequence_saved();
}
FM_HOOK_CALL(storage_file_complete_step, storage_file_update_numbering_after_step, 1, numbered, FM_PHASE_MAIN);
FM_HOOK_CALL(storage_file_complete_step_async, storage_file_update_numbering_after_step, 1, numbered, FM_PHASE_MAIN);

/* Stock's record requests (focus moves, captures, mode changes) hold an event
 * reference until they complete. ui_get_record_transition_policy refuses to
 * start a capture while any of these is held, the captures' own two aside.
 * Starting one all the same can freeze the camera. */
static bool requests_held(void)
{
    static const unsigned char requests[] = {1, REQUEST_BURST, 4, 6, 7, 8, REQUEST_MOVIE, 10, 11, 12, 13, REQUEST_SINGLE, 15};
    for (unsigned int i = 0; i < sizeof requests; ++i)
        if (held(requests[i])) return true;
    return false;
}

/* Stock's REC machine is on live view: a half press, a self-timer, a capture,
 * an image review, a lens move and every screen over live view are other
 * states of it. Stock's release gate answers for the focus ring, always no
 * outside manual focus. */
bool FM_CaptureSequenceProvider_atRest(void)
{
    const unsigned int state = record_transition_state[REC_MACHINE];
    return (state == REC_LIVE || state == REC_LIVE_MAGNIFIED) && FM_CameraState_recIdle() &&
           !requests_held() && (!FM_Focus_isManual() || ui_update_record_release_eligibility(0));
}

/* The movie button records in STILL IMAGE drive too. */
bool FM_CaptureSequenceProvider_shootingDisplay(void)
{
    int (*presenter)(void) = x70_menu_presenter_open;
    return x70_menu_rec_without_active_menu() && !(presenter && presenter()) && !held(REQUEST_MOVIE);
}

/* Behind the shutter keys, in the same UI queue. */
int FM_CaptureSequenceProvider_post(void (*run)(void)) { return x70_menu_post(run); }

/* Stock shutter keys S1 and S2. */
bool FM_CaptureSequenceProvider_press(void) { return !ui_send_event(7, 0) && !ui_send_event(8, 0); }

void FM_CaptureSequenceProvider_release(void)
{
    (void)ui_send_event(0x88, 0);
    (void)ui_send_event(0x87, 0);
}
