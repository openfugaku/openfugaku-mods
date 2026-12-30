#include <assert.h>

#include "../xpp/post.c"

static unsigned int sends;
#ifdef TEST_TASK_SOURCE
static unsigned int current_task;

unsigned int dispatch_current_task(void)
{
    return current_task;
}
#define EXPECTED_SOURCE 0x45u
#else
#define EXPECTED_SOURCE 1u
#endif

static void work(void)
{
    assert(0 && "posting must not execute the callback inline");
}

int uilib_message_send(unsigned int queue, const struct uilib_message *message)
{
    const unsigned int *payload = message->payload;
    ++sends;
    assert(queue == 0x2eu && message->queue == 0x2eu);
    assert(message->command == 0x141bu && message->source == EXPECTED_SOURCE);
    assert(message->bytes == 16);
    assert(payload[0] == 0x5045u && payload[1] == 1u);
    assert(payload[2] == (unsigned int)(uintptr_t)work && payload[3] == 0u);
    return -7;
}

int main(void)
{
    assert(x70_uilib_post(0) == -22 && sends == 0);
#ifdef TEST_TASK_SOURCE
    assert(x70_uilib_post(work) == -22 && sends == 0);
    current_task = 0x45u;
#endif
    assert(x70_uilib_post(work) == -7 && sends == 1);
    return 0;
}
