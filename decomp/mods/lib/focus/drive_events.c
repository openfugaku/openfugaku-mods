/* The focus drive events' records, built the same way on every generation. A
 * generation's drive-events implementation hooks its stock AF drive wrappers
 * and lens drive completions and calls these with what it saw. */
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 10 && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#include "include/fm_focus_drive_events.h"

FM_EVENT_DEFINE(FM_FocusDriveSent);
FM_EVENT_DEFINE(FM_FocusPositionRead);

void FM_Focus_driveSent(int stop, const uint16_t *request)
{
    const uint8_t *bytes = (const uint8_t *)request;
    struct FM_FocusDriveSent drive = {
        stop, stop || bytes[2] != 0, request[0] & 0x7fffu, (int16_t)request[5],
        bytes[2] | (unsigned int)bytes[3] << 8 | (unsigned int)bytes[4] << 16 | (unsigned int)bytes[5] << 24,
    };
    FM_FocusDriveSent_emit(&drive);
}

void FM_Focus_positionRead(unsigned int message, int after_result, unsigned int status,
                           int position, int reply)
{
    struct FM_FocusPositionRead read = { message, after_result, status, position, reply };
    FM_FocusPositionRead_emit(&read);
}
