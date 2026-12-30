/* The injected keys of post.c against a made-up `ui` queue: when a queued press reaches stock. The target's own facts
 * and USB_CABLE, stock's code for the cable, come from the Python side. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../post.c"

volatile unsigned char ui_mode = 3;             /* REC */
char ui_screen_request[8];
void ui_screen_request_send(void *request) { (void)request; }
int FM_XppUi_started(void) { return 1; }
int xpp_menu_entries_key(unsigned int *code, unsigned int flags) { (void)code; (void)flags; return 0; }
int xpp_menu_input(unsigned int code, unsigned int argument, unsigned int flags)
{ (void)code; (void)argument; (void)flags; return 0; }

enum { MENU_OK = 1, PRESS = 0, HELD = 0x400, RELEASE = 0x800, OTHER_EVENT = 0x4000, FIFO = 64 };
static struct ui_event fifo[FIFO], block;
static unsigned int head, tail;

int ui_post_message(const struct ui_message *message)
{
    fifo[tail++ % FIFO] = (struct ui_event){message->code, message->argument, 0};
    return 0;
}

int stock_next_event(struct ui_event *event)
{
    assert(head != tail);
    *event = fifo[head++ % FIFO];
    return 0;
}

/* The camera sends `code`; the `ui` task then takes every event waiting. Returns the injected keys routed to stock. */
static unsigned int camera(unsigned int code, unsigned int flags)
{
    unsigned int before = xpp_menu_injected_keys, args[4];
    fifo[tail++ % FIFO] = (struct ui_event){code, 0, (unsigned short)flags};
    while (head != tail) {
        args[0] = (unsigned int)(uintptr_t)&block;
        assert(ui_next_event_hook(args) == 1);
    }
    return xpp_menu_injected_keys - before;
}

int main(void)
{
    unsigned int code;
    /* The cable goes in and stays in: a press and its release go with the next event. */
    assert(!camera(USB_CABLE, PRESS) && !camera(USB_CABLE, HELD));
    assert(!xpp_menu_post_key(MENU_OK));
    if (camera(OTHER_EVENT, 0) != 2) {
        fprintf(stderr, "an injected press waits for the USB cable to be pulled out\n");
        return 1;
    }
    /* Every other code below 16 is a key that holds the press back until it comes up, with the cable in ... */
    for (code = 1; code < 16; ++code) {
        if (code == USB_CABLE) continue;
        assert(!camera(code, PRESS) && !xpp_menu_post_key(MENU_OK));
        assert(!camera(OTHER_EVENT, 0) && !camera(code, HELD));
        assert(camera(code, RELEASE) == 2 && !real_keys_down);
    }
    /* ... and when the cable comes out or goes in while the key is down. */
    assert(!camera(3, PRESS) && !xpp_menu_post_key(MENU_OK));
    assert(!camera(USB_CABLE, RELEASE) && !camera(USB_CABLE, PRESS) && !camera(USB_CABLE, RELEASE));
    assert(camera(3, RELEASE) == 2);
    assert(key_head == key_tail && !marks_out);
    return 0;
}
