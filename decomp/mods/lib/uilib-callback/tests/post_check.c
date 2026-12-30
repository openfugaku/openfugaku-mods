#include "x70_uilib_callback.h"
#include "api.h"
#include <assert.h>
#include <string.h>

struct captured_message {
    unsigned short type;
#ifdef TEST_XE5
    unsigned short task;
    unsigned short category;
#else
    unsigned char task;
    unsigned char category;
#endif
    unsigned int length;
    const void *data;
};

static int loaded_status, sends;
static unsigned int sent_channel;
static struct captured_message sent;
static unsigned char sent_payload[0x20];

int overlay_unit_wait_loaded(unsigned int unit, int timeout)
{
    assert(unit == 0 && timeout == 0);
    return loaded_status;
}
int dispatch_current_task(void) { return 0x15a; }
int dispatch_send_message(unsigned int channel, const struct configuration_message *message)
{
    ++sends;
    sent_channel = channel;
    memcpy(&sent, message, sizeof sent);
    assert(sent.length == sizeof sent_payload);
    memcpy(sent_payload, sent.data, sizeof sent_payload);
    return 0;
}

static void callback(void) {}

int main(void)
{
    void (*read_back)(void);
    unsigned short event;
    unsigned int i;

    assert(x70_uilib_post(0) == -22 && sends == 0);
    loaded_status = -50;
    assert(x70_uilib_post(callback) == -11 && sends == 0);
    loaded_status = 0;
    assert(x70_uilib_post(callback) == 0 && sends == 1);
#ifdef TEST_XE5
    assert(sent_channel == 0x5f);
    assert(sent.type == 0x140b && sent.task == 0x15a && sent.category == 0x5f);
#else
    assert(sent_channel == 0x3b);
    assert(sent.type == 0x13f7 && sent.task == 0x5a && sent.category == 0x3b);
#endif
    memcpy(&event, sent_payload, sizeof event);
    assert(event == 0x3000);
    for (i = 2; i < 0x10; ++i)
        assert(sent_payload[i] == 0);
    memcpy(&read_back, sent_payload + 0x10, sizeof read_back);
    assert(read_back == callback);
    for (i = 0x18; i < 0x20; ++i)
        assert(sent_payload[i] == 0);
    return 0;
}
