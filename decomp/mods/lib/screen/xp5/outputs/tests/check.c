#include <assert.h>
#include <string.h>

#include "target/fm_screen_provider.h"

volatile uint32_t fixture_route;

static void outputs_follow_the_route(void)
{
    struct FM_ScreenOutputs outputs;
    struct FM_ScreenCapabilities capabilities;

    fixture_route = 0;
    assert(FM_Screen_providerOutputs(&outputs));
    assert(outputs.present == ((1u << FM_SCREEN_LCD) | (1u << FM_SCREEN_EVF)));
    assert(outputs.active == FM_SCREEN_LCD && !outputs.hdmi_connected);
    capabilities = FM_Screen_providerCapabilities();
    assert(capabilities.outputs == outputs.present && capabilities.active == (1u << FM_SCREEN_LCD));
    assert(capabilities.layers == 0 && capabilities.readback == 0 && capabilities.present == 0);
    assert(capabilities.session == 1 && !capabilities.hdmi_connected);

    fixture_route = 1;
    assert(FM_Screen_providerOutputs(&outputs) && outputs.active == FM_SCREEN_EVF);
    assert(FM_Screen_providerCapabilities().active == (1u << FM_SCREEN_EVF));

    /* A route this part does not name has no active output. */
    fixture_route = 2;
    assert(!FM_Screen_providerOutputs(&outputs));
    assert(FM_Screen_providerCapabilities().active == 0);
    fixture_route = 0;
    assert(FM_Screen_providerRevision() == 0);
}

static void sessions_are_exclusive_and_only_for_present_outputs(void)
{
    struct FM_ScreenSession *lcd = FM_Screen_providerTake(FM_SCREEN_LCD);
    struct FM_ScreenSession *evf = FM_Screen_providerTake(FM_SCREEN_EVF);
    assert(lcd && evf && lcd != evf);
    assert(!FM_Screen_providerTake(FM_SCREEN_LCD));
    assert(!FM_Screen_providerTake(FM_SCREEN_HDMI));
    assert(!FM_Screen_providerTake(FM_SCREEN_OUTPUTS));
    FM_Screen_providerGive(lcd);
    assert(FM_Screen_providerTake(FM_SCREEN_LCD) == lcd);
    FM_Screen_providerGive(lcd);
    FM_Screen_providerGive(evf);
}

static void unavailable_operations_refuse(void)
{
    struct FM_ScreenSession *session = FM_Screen_providerTake(FM_SCREEN_LCD);
    struct FM_ScreenLayer layer = {1, 0, 0, 8, 8, 100};
    struct FM_ScreenFrame frame = {1, 8, 8, 32, &layer};
    struct FM_ScreenReadback readback = {0, 0, 0, 0};
    uint32_t reached = 7;
    char pixel[4];
    assert(!FM_Screen_providerShow(session, &layer, pixel));
    assert(!FM_Screen_providerHide(session, 1));
    assert(!FM_Screen_providerOpacity(session, 50));
    assert(!FM_Screen_providerPresent(session, &frame, &reached) && reached == 7);
    assert(!FM_Screen_providerReadback(&readback));
    assert(!FM_Screen_providerFreeze(session));
    FM_Screen_providerUnfreeze(session);
    FM_Screen_providerGive(session);
}

int main(void)
{
    outputs_follow_the_route();
    sessions_are_exclusive_and_only_for_present_outputs();
    unavailable_operations_refuse();
    return 0;
}
