/* The display owner over a body whose output, clock and context the check sets. */
#include "utest.h"
#include "fm_focal_host.h"
#include "fm_focal_host_display.h"
#include "target/fm_focal_host_provider.h"

static unsigned int clock_ms;
static enum FM_FocalDisplayOwner output;

unsigned int FM_FocalHost_timestampMs(void) { return clock_ms; }
void FM_FocalHost_schedule(void) {}
void FM_FocalHost_redraw(void) {}
int FM_FocalHost_failed(void) { return 0; }
int FM_FocalHost_contextUsable(void) { return 1; }
int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void)) { (void)ms; (void)wake; return 0; }
void FM_FocalHostProvider_text(const char *text, unsigned int value) { (void)text; (void)value; }
enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason, uint32_t *facts)
{
    (void)reason;
    *facts = 0;
    return output;
}

/* X-E2S, release boot in the emulator: stock turned the panel off 92 ms after
 * power-on, and the first frame step at 2,055 ms ended that hold as an output
 * switch stock never finished. */
UTEST(display_owner, the_panel_at_power_on_is_not_held)
{
    clock_ms = 50;
    output = FM_FOCAL_DISPLAY_LCD;
    FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_HELD);
    ASSERT_EQ(FM_FOCAL_DISPLAY_FREE, FM_FocalDisplay_held());
    clock_ms = 2055;
    FM_FocalDisplay__follow();
    ASSERT_EQ(FM_FOCAL_DISPLAY_LCD, FM_FocalDisplay_owner());
    ASSERT_EQ(0, FM_FocalDisplayStatus.failure);
    ASSERT_EQ(FM_FOCAL_DISPLAY_WAIT_NONE, FM_FocalDisplayStatus.waiting);

    /* Once Focal has owned the display, a switch is held, and one that stock
     * never finishes is still recorded. */
    FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_HELD);
    ASSERT_EQ(FM_FOCAL_DISPLAY_HELD, FM_FocalDisplay_held());
    clock_ms += FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS - 1u;
    FM_FocalDisplay__follow();
    ASSERT_EQ(FM_FOCAL_DISPLAY_HELD, FM_FocalDisplay_held());
    ASSERT_EQ(0, FM_FocalDisplayStatus.failure);
    clock_ms += 1u;
    FM_FocalDisplay__follow();
    ASSERT_EQ(FM_FOCAL_DISPLAY_FREE, FM_FocalDisplay_held());
    ASSERT_EQ(FM_FOCAL_ERROR_OUTPUT_HOLD, FM_FocalDisplayStatus.failure);
}

UTEST_MAIN();
