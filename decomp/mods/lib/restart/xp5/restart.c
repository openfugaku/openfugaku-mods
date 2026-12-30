/*
 * X-Processor 5 restart request.
 *
 * Stock's power-off sender takes a pointer to three 32-bit words, the request
 * code, the wake deadline in seconds and an unused word, queues the power-off
 * for stock's own tasks and returns. The power-off arms the wake alarm and cuts
 * the supply; the camera boots again when the alarm is due. The restart catalog
 * (fujimod/catalog/firmware/<id>/restart.generated.json) records the sender
 * (target field restart_sender) and the parameter layout; this layout is the
 * same on every X-Processor 5 body that has a record.
 *
 * The task that runs the queued power-off is pinned to core 0. Its power-off
 * routine (target field restart_power_off) takes no argument: it reads the
 * received message through a pointer (restart_power_off_parameters), so any
 * other task can run it on a message of its own.
 */
#include "../include/fm_camera_restart.h"
#include "restart_xp5_target.generated.h"

#define REQUEST_POWER_OFF_WITH_WAKE 0x87u
#define MAX_WAKE_SECONDS 255u

/* The parameter block: request code, wake deadline in seconds, one unused word. */
enum { PARAMETER_REQUEST, PARAMETER_WAKE_SECONDS, PARAMETER_RESERVED, PARAMETER_WORDS };

/* The message the sender queues: the same words at the power-off's offsets. */
enum { MESSAGE_REQUEST, MESSAGE_UNUSED, MESSAGE_WAKE_SECONDS, MESSAGE_RESERVED, MESSAGE_WORDS };

typedef void (*PowerOffSender)(const unsigned int *parameters);
typedef void (*PowerOff)(void);

static FM_CameraRestartFlush flushSettings;
static volatile unsigned int requested;

FM_CameraRestartFlush FM_CameraRestart_setFlush(FM_CameraRestartFlush flush)
{
    FM_CameraRestartFlush previous = flushSettings;
    flushSettings = flush;
    return previous;
}

int FM_CameraRestart_request(unsigned int wake_seconds)
{
    unsigned int parameters[PARAMETER_WORDS];
    PowerOffSender sender = (PowerOffSender)(unsigned long)RESTART_XP5_RESTART_SENDER;
    if (wake_seconds < 1u || wake_seconds > MAX_WAKE_SECONDS)
        return FM_CAMERA_RESTART_BAD_WAKE;
    if (__atomic_exchange_n(&requested, 1u, __ATOMIC_ACQ_REL))
        return FM_CAMERA_RESTART_BUSY;
    if (flushSettings) {
        int status = flushSettings();
        if (status) {
            __atomic_store_n(&requested, 0u, __ATOMIC_RELEASE);
            return status > 0 ? FM_CAMERA_RESTART_FLUSH_PENDING : FM_CAMERA_RESTART_FLUSH_FAILED;
        }
    }
    parameters[PARAMETER_REQUEST] = REQUEST_POWER_OFF_WITH_WAKE;
    parameters[PARAMETER_WAKE_SECONDS] = wake_seconds;
    parameters[PARAMETER_RESERVED] = 0u;
    sender(parameters);
    return FM_CAMERA_RESTART_REQUESTED;
}

void FM_CameraRestart_withoutFlush(void)
{
    const unsigned int *volatile *received =
        (const unsigned int *volatile *)(unsigned long)RESTART_XP5_RESTART_POWER_OFF_PARAMETERS;
    PowerOff powerOff = (PowerOff)(unsigned long)RESTART_XP5_RESTART_POWER_OFF;
    unsigned int message[MESSAGE_WORDS] = {0};
    message[MESSAGE_REQUEST] = REQUEST_POWER_OFF_WITH_WAKE;
    /* A clock time long past: the power-off then arms its shortest alarm, one second. */
    message[MESSAGE_WAKE_SECONDS] = 1u;
    *received = message;
    powerOff();
}
