#include <assert.h>

/* The host test invokes the replacement call directly. */
#define FM_HOOK_BL(site, replacement)
#define FM_HOOK_BL_SITE(site, replacement)
#include "../vglib.c"

enum { STOCK_SCENE = 0x176c, STOCK_SHUTDOWN = 0x176b };

volatile unsigned char vglib_transition_active;
static unsigned int sent, ran, next_message, message_count, native_requests;
static int send_status, busy;
static unsigned short messages[4];

int vglib_send_message(unsigned int type, unsigned int length, const void *payload)
{
    assert(type == FM_VGLIB_WAKE && !length && !payload);
    ++sent;
    return send_status;
}

int dispatch_receive_message(unsigned int queue, void *opaque, unsigned int wait)
{
    struct FM_VglibMessage *message = opaque;
    assert(queue == 0x59 && wait == ~0u);
    if (next_message == message_count) return -50;
    message->type = messages[next_message++];
    message->length = 0;
    return 0;
}

void FM_xpp_window_begin_native_request(void) { ++native_requests; }
void FM_xpp_window_play_pass_begins(void) { assert(!vglib_transition_active); }

static int render(void) { ++ran; return busy; }
static int different(void) { assert(0); return 0; }

int main(void)
{
    struct FM_VglibMessage message = {0};
    send_status = -62;
    assert(FM_XppVglib_post(render) == -62);
    send_status = 0;
    assert(FM_XppVglib_post(render) == 0);
    assert(FM_XppVglib_post(render) == 0);
    assert(FM_XppVglib_post(different) == -16);
    assert(sent == 2);

    messages[0] = STOCK_SCENE;
    messages[1] = FM_VGLIB_WAKE;
    messages[2] = STOCK_SHUTDOWN;
    messages[3] = STOCK_SCENE;
    message_count = 4;
    assert(FM_vglib_receive(0x59, &message, ~0u) == 0);
    assert(message.type == STOCK_SCENE && ran == 0);
    vglib_transition_active = 1;
    assert(FM_vglib_receive(0x59, &message, ~0u) == 0);
    assert(message.type == STOCK_SHUTDOWN && ran == 0);
    vglib_transition_active = 0;
    assert(FM_vglib_receive(0x59, &message, ~0u) == 0);
    assert(message.type == STOCK_SCENE && ran == 1);
    assert(FM_vglib_receive(0x59, &message, ~0u) == -50);
    assert(ran == 1 && native_requests == 3);

    busy = 1;
    next_message = 0;
    messages[0] = FM_VGLIB_WAKE;
    messages[1] = FM_VGLIB_WAKE;
    messages[2] = STOCK_SCENE;
    messages[3] = STOCK_SCENE;
    assert(FM_XppVglib_post(render) == 0);
    assert(FM_vglib_receive(0x59, &message, ~0u) == 0);
    assert(message.type == STOCK_SCENE && ran == 2);
    assert(FM_XppVglib_post(render) == 0 && sent == 3);
    busy = 0;
    assert(FM_vglib_receive(0x59, &message, ~0u) == 0);
    assert(message.type == STOCK_SCENE && ran == 3);

    /* A busy job waits for a stock request. A covered scene the UI task
     * completed without submitting counts as one: it wakes VGLIB once and
     * the job retries before any stock message arrives. */
    busy = 1;
    next_message = 0;
    messages[0] = FM_VGLIB_WAKE;
    message_count = 1;
    assert(FM_XppVglib_post(render) == 0 && sent == 4);
    assert(FM_vglib_receive(0x59, &message, ~0u) == -50);
    assert(ran == 4);
    FM_XppVglib_stockPassed();
    FM_XppVglib_stockPassed();
    assert(sent == 5);
    busy = 0;
    next_message = 0;
    messages[0] = FM_VGLIB_WAKE;
    messages[1] = STOCK_SCENE;
    message_count = 2;
    assert(FM_vglib_receive(0x59, &message, ~0u) == 0);
    assert(message.type == STOCK_SCENE && ran == 5 && native_requests == 6);
    return 0;
}
