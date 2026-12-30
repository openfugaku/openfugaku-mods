#include "fm_event.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "x70_record_half_press.h"

extern int ui_rec_s1_candidate(void);
extern int image_service_send_0204(const unsigned int *parameters);
X70_SHARED static int binding_status = -115;
X70_SHARED static void (*previous_observer)(unsigned int, unsigned int, unsigned int);

int x70_record_half_press_ready(void)
{
    return binding_status ? binding_status : x70_lifetime_stopping() ? -16 : 0;
}

/* Matching ui_rec_s1_candidate allocates category20b's exact token at +0xc
 * before this send. Observe its result; do not allocate another reference. */
int x70_record_half_press_send(const unsigned int *parameters)
{
    struct x70_record_half_press_event event;
    event.kind = X70_RECORD_HALF_PRESS_REQUEST;
    event.token = parameters[3];
    event.code = event.phase = 0;
    event.status = image_service_send_0204(parameters);
    if (!x70_record_half_press_ready()) x70_record_half_press_publish(&event);
    return event.status;
}
FM_HOOK_CALL(ui_rec_s1_candidate, image_service_send_0204, 1, x70_record_half_press_send);

void x70_record_half_press_input(unsigned int code, unsigned int token, unsigned int phase)
{
    if ((code == 0x816 || code == 0x829) && (token >> 16) == 0x20b) {
        struct x70_record_half_press_event event;
        event.kind = X70_RECORD_HALF_PRESS_COMPLETE;
        event.token = token; event.code = code; event.phase = phase; event.status = 0;
        x70_record_half_press_publish(&event);
    }
    if (previous_observer) previous_observer(code, token, phase);
}

void x70_record_half_press_initialize(void)
{
    if (!binding_status) return;
    previous_observer = x70_menu_input_observer;
    binding_status = x70_stock_store(&x70_menu_input_observer,
        (unsigned int)x70_record_half_press_input);
}
FM_ON(FM_BootSettings, x70_record_half_press_initialize);
