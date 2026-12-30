/* The AF focus drive wrappers send a 14-byte request through
 * lens_focus_drive_request_send. The lens task's two drive completions read
 * the focus position once each through lens_focus_position_read. The focus
 * interface builds and emits the records. */
#include "api.h"
#include "fm_event.h"
#include "../../../../include/fm_focus_drive_events.h"
#include "x70mod.h"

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

FM_HOOK_CALL(af_lens_focus_drive, lens_focus_drive_request_send, 1, drive_sent);
FM_HOOK_CALL(af_lens_focus_drive_stop, lens_focus_drive_request_send, 1, stop_sent);
FM_HOOK_CALL(lens_drive_done_position_update, lens_focus_position_read, 1, read_after_result);
FM_HOOK_CALL(lens_drive_done_position_read, lens_focus_position_read, 1, read_after_plain);
