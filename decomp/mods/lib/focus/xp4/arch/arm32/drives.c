/* The AF focus drive wrappers send a 14-byte request through
 * lens_focus_drive_request_send, laid out as on X-Processor 5 (u16 speed +0,
 * positioned +2, s16 target +10). The lens task's two drive completions read
 * the focus position once each through lens_focus_position_read. The focus
 * interface builds and emits the records.
 * The X-S10 3.11 sites and their words: targets/xs10-311.json symbol_evidence. */
#include <stdint.h>

#include "fm_event.h"
#include "../../../include/fm_focus_drive_events.h"
#include "x70mod.h"

void lens_focus_drive_request_send(const uint16_t *request, void (*done)(void));
uint32_t lens_focus_position_read(uint8_t limit);
/* The four BL sites: each wrapper's only call to the request send, and each
 * completion's call to the position read. X-Processor 4 images take BL hooks
 * at named sites, not call records. */
extern const uint32_t lens_focus_drive_send_call;       /* in af_lens_focus_drive */
extern const uint32_t lens_focus_drive_stop_send_call;  /* in af_lens_focus_drive_stop */
extern const uint32_t lens_drive_done_update_read_call; /* in lens_drive_done_position_update */
extern const uint32_t lens_drive_done_read_call;        /* in lens_drive_done_position_read */
extern volatile int16_t lens_focus_position;
extern volatile uint16_t lensdc_message;
extern volatile int16_t lens_focus_position_reply;

static void drive_sent(const uint16_t *request, void (*done)(void))
{
    FM_Focus_driveSent(0, request);
    lens_focus_drive_request_send(request, done);
}

static void stop_sent(const uint16_t *request, void (*done)(void))
{
    FM_Focus_driveSent(1, request);
    lens_focus_drive_request_send(request, done);
}

static uint32_t read_after(int after_result, uint8_t limit)
{
    uint32_t status = lens_focus_position_read(limit);
    FM_Focus_positionRead(lensdc_message, after_result, status, lens_focus_position,
                          lens_focus_position_reply);
    return status;
}

static uint32_t read_after_result(uint8_t limit)
{
    return read_after(1, limit);
}

static uint32_t read_after_plain(uint8_t limit)
{
    return read_after(0, limit);
}

FM_HOOK_BL(&lens_focus_drive_send_call, drive_sent);
FM_HOOK_BL(&lens_focus_drive_stop_send_call, stop_sent);
FM_HOOK_BL(&lens_drive_done_update_read_call, read_after_result);
FM_HOOK_BL(&lens_drive_done_read_call, read_after_plain);
