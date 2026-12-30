/* X-Processor 5 picture outputs.
 *
 * Stock keeps a display route index in the panel word of the LCD controller
 * context (lcdc_context1 + 0xa4; the word is read as a route index 0..3 by the
 * context update at 0x014350b0 on the X-S20 3.30). Route 0 is the rear LCD:
 * the log-zebras and false-color ports select the rear LCD with it. Route 1 is
 * taken to be the EVF; that assignment is not measured. Any other route is
 * not named here and the outputs answer false for it.
 *
 * Layers, presentation, readback and freezing are unavailable and the
 * capabilities say so. HDMI is not reported: its state machine's states are not
 * located, so it is neither present nor announced. Nothing announces a route
 * change either (revision stays 0): no writer of the word is hooked. */
#include "fm_event.h"
#include "x70mod.h"
#include "../../include/target/fm_screen_provider.h"

#include "screen_xp5_outputs_target.generated.h"

#define LCD_BIT (1u << FM_SCREEN_LCD)
#define EVF_BIT (1u << FM_SCREEN_EVF)

enum { ROUTE_REAR_LCD = 0, ROUTE_EVF = 1 };

struct FM_ScreenSession {
    FM_ScreenOutput output;
    unsigned char held;
};

static X70_SHARED struct FM_ScreenSession sessions[FM_SCREEN_OUTPUTS];

static uint32_t route(void)
{
    return *(volatile const uint32_t *)SCREEN_XP5_OUTPUTS_DISPLAY_ROUTE_WORD;
}

static const uint32_t present_outputs = LCD_BIT | EVF_BIT;

struct FM_ScreenCapabilities FM_Screen_providerCapabilities(void)
{
    struct FM_ScreenCapabilities capabilities;
    uint32_t active = route();
    capabilities.outputs = present_outputs;
    capabilities.active = 0;
    capabilities.layers = 0;
    capabilities.readback = 0;
    capabilities.present = 0;
    capabilities.session = 1;
    capabilities.hdmi_connected = false;
    if (active == ROUTE_REAR_LCD) capabilities.active = LCD_BIT;
    else if (active == ROUTE_EVF) capabilities.active = EVF_BIT;
    return capabilities;
}

bool FM_Screen_providerOutputs(struct FM_ScreenOutputs *out)
{
    uint32_t active = route();
    out->present = present_outputs;
    out->hdmi_connected = false;
    if (active == ROUTE_REAR_LCD) out->active = FM_SCREEN_LCD;
    else if (active == ROUTE_EVF) out->active = FM_SCREEN_EVF;
    else return false;
    return true;
}

uint32_t FM_Screen_providerRevision(void)
{
    return 0;
}

struct FM_ScreenSession *FM_Screen_providerTake(FM_ScreenOutput output)
{
    struct FM_ScreenSession *session;
    if (output >= FM_SCREEN_OUTPUTS || !(present_outputs & (1u << output))) return 0;
    session = &sessions[output];
    if (__sync_lock_test_and_set(&session->held, 1)) return 0;
    session->output = output;
    return session;
}

void FM_Screen_providerGive(struct FM_ScreenSession *session)
{
    unsigned int index = session->output;
    if (index < FM_SCREEN_OUTPUTS && &sessions[index] == session)
        __sync_lock_release(&session->held);
}

bool FM_Screen_providerShow(struct FM_ScreenSession *session,
                            const struct FM_ScreenLayer *layer, const void *pixels)
{
    (void)session;
    (void)layer;
    (void)pixels;
    return false;
}

bool FM_Screen_providerHide(struct FM_ScreenSession *session, uint32_t layer)
{
    (void)session;
    (void)layer;
    return false;
}

bool FM_Screen_providerOpacity(struct FM_ScreenSession *session, uint8_t percent)
{
    (void)session;
    (void)percent;
    return false;
}

bool FM_Screen_providerPresent(struct FM_ScreenSession *session,
                               const struct FM_ScreenFrame *frame, uint32_t *reached)
{
    (void)session;
    (void)frame;
    (void)reached;
    return false;
}

bool FM_Screen_providerReadback(struct FM_ScreenReadback *out)
{
    (void)out;
    return false;
}

bool FM_Screen_providerFreeze(struct FM_ScreenSession *session)
{
    (void)session;
    return false;
}

void FM_Screen_providerUnfreeze(struct FM_ScreenSession *session)
{
    (void)session;
}

bool FM_Screen_providerScanningOut(const void *pixels)
{
    (void)pixels;
    return false;
}
