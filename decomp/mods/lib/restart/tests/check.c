#include "fm_camera_restart.h"

#include <assert.h>
#include <string.h>

struct parameters { unsigned int request, wake_seconds, reserved; };

static struct parameters sent[4];
static unsigned int sends, flushes, order;
static int flush_result;

void check_sender(const unsigned int *parameters)
{
    memcpy(&sent[sends++], parameters, sizeof sent[0]);
    order = order * 10u + 2u;
}

const unsigned int *volatile check_received;
static unsigned int power_offs;

/* Stock never returns from here; the host check does, to read the message. */
void check_power_off(void)
{
    assert(check_received[0] == 0x87u && check_received[1] == 0u);
    assert(check_received[2] == 1u && check_received[3] == 0u);
    power_offs++;
}

static int flush(void)
{
    flushes++;
    order = order * 10u + 1u;
    return flush_result;
}

int main(void)
{
    /* Without a flush the request goes straight to the sender. */
    assert(FM_CameraRestart_request(0u) == FM_CAMERA_RESTART_BAD_WAKE);
    assert(FM_CameraRestart_request(256u) == FM_CAMERA_RESTART_BAD_WAKE);
    assert(sends == 0u);

    /* A failing or unfinished flush sends nothing and leaves the request repeatable. */
    assert(FM_CameraRestart_setFlush(flush) == 0);
    flush_result = 1;
    assert(FM_CameraRestart_request(3u) == FM_CAMERA_RESTART_FLUSH_PENDING);
    flush_result = -5;
    assert(FM_CameraRestart_request(3u) == FM_CAMERA_RESTART_FLUSH_FAILED);
    assert(FM_CameraRestart_request(3u) == FM_CAMERA_RESTART_FLUSH_FAILED);
    assert(sends == 0u && flushes == 3u);

    /* The flush runs first, then the sender gets the catalog's request code and the deadline once. */
    flush_result = 0;
    order = 0u;
    assert(FM_CameraRestart_request(255u) == FM_CAMERA_RESTART_REQUESTED);
    assert(order == 12u && sends == 1u);
    assert(sent[0].request == 0x87u && sent[0].wake_seconds == 255u && sent[0].reserved == 0u);

    /* A second request while one is pending sends and flushes nothing more. */
    assert(FM_CameraRestart_request(1u) == FM_CAMERA_RESTART_BUSY);
    assert(sends == 1u && flushes == 4u);

    /* With a request queued that nothing serves, the caller powers off itself: no flush, no message sent. */
    FM_CameraRestart_withoutFlush();
    assert(power_offs == 1u && sends == 1u && flushes == 4u);

    assert(FM_CameraRestart_setFlush(0) == flush);
    return 0;
}
