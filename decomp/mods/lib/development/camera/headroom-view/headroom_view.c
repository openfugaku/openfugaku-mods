#include "x70mod.h"
#include "fm_event.h"
#include "film_live_override.h"
#include "../../include/fm_development_headroom.h"
#include "../../include/target/fm_development_headroom_provider.h"

/* The UI task writes it and the live publisher reads it, on another core. */
X70_SHARED static volatile int shown;
int FM_Development_headroomStatus;

void FM_Development_setHeadroomView(bool on)
{
    shown = on;
    __asm__ volatile("dmb" ::: "memory");
}

static int active(void) { return shown && FM_Development_headroomAllowed(); }

static void initialize(void)
{
    static X70_SHARED struct film_live_override_state state;
    static const struct film_live_override policy = {.priority = 10, .active = active,
                                                     .word = FM_Development_headroomWord};
    FM_Development_headroomStatus = film_register_live_override(&policy, &state);
}
FM_ON(FM_BootSettings, initialize);
