#include "fm_screen.h"
#include "target/fm_screen_provider.h"

FM_NOTICE_EVENT_DEFINE(FM_ScreenChanged)
FM_EVENT_DEFINE(FM_ScreenPresented)

FM_ScreenState FM_screenState(void)
{
    FM_ScreenState state;
    state.outputs.present = 0;
    state.outputs.active = 0;
    state.outputs.hdmi_connected = false;
    state.revision = FM_Screen_providerRevision();
    (void)FM_Screen_providerOutputs(&state.outputs);
    return state;
}

bool FM_Screen_capabilities(FM_ScreenCapabilities *out)
{
    if (!out) return false;
    *out = FM_Screen_providerCapabilities();
    return true;
}

bool FM_Screen_outputs(FM_ScreenOutputs *out)
{
    if (!out) return false;
    return FM_Screen_providerOutputs(out);
}

FM_ScreenSession *FM_Screen_take(FM_ScreenOutput output)
{
    if (output < FM_SCREEN_LCD || output >= FM_SCREEN_OUTPUTS) return 0;
    return FM_Screen_providerTake(output);
}

void FM_Screen_give(FM_ScreenSession *session)
{
    if (session) FM_Screen_providerGive(session);
}

bool FM_Screen_show(FM_ScreenSession *session, const FM_ScreenLayer *layer,
                    const void *pixels)
{
    if (!session || !layer || !pixels || !layer->id || !layer->width ||
        !layer->height || layer->opacity > 100) return false;
    return FM_Screen_providerShow(session, layer, pixels);
}

bool FM_Screen_hide(FM_ScreenSession *session, uint32_t layer)
{
    return session && layer && FM_Screen_providerHide(session, layer);
}

bool FM_Screen_scanningOut(const void *pixels)
{
    return pixels && FM_Screen_providerScanningOut(pixels);
}

bool FM_Screen_opacity(FM_ScreenSession *session, uint8_t percent)
{
    if (!session || percent > 100) return false;
    return FM_Screen_providerOpacity(session, percent);
}

bool FM_Screen_present(FM_ScreenSession *session, const FM_ScreenFrame *frame,
                       uint32_t *reached)
{
    if (!session || !frame || !frame->pixels || !frame->width || !frame->height) return false;
    return FM_Screen_providerPresent(session, frame, reached);
}

bool FM_Screen_readback(FM_ScreenReadback *out)
{
    if (!out || !out->pixels || !out->pitch) return false;
    return FM_Screen_providerReadback(out);
}

bool FM_Screen_freeze(FM_ScreenSession *session)
{
    return session && FM_Screen_providerFreeze(session);
}

void FM_Screen_unfreeze(FM_ScreenSession *session)
{
    if (session) FM_Screen_providerUnfreeze(session);
}
