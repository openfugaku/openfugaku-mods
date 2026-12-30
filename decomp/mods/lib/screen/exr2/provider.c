#include "x70mod.h"
#include "api.h"
#include "drivers/display/output_configuration_state.h"
#include "drivers/hdmi/hdmi_state.h"
#include "../include/fm_display_engine.h"
#include "../include/target/fm_screen_provider.h"
#include "../include/x70_compositor.h"

#define LCD_BIT (1u << FM_SCREEN_LCD)
#define HDMI_BIT (1u << FM_SCREEN_HDMI)

int FM_DisplayEngine_selected(void)
{
    return display_configuration_selection.bridge_mode == 0 &&
           display_configuration_selection.primary_source == 0;
}

struct FM_ScreenSession {
    FM_ScreenOutput output;
    unsigned char held;
};

static X70_SHARED struct FM_ScreenSession sessions[FM_SCREEN_OUTPUTS];
static X70_SHARED volatile unsigned int screen_revision;
static X70_SHARED uint32_t layer_ids[X70_COMPOSITOR_OVERLAYS];

static int hdmiConnected(void)
{
    return hdmi_runtime.state == 7;
}

static unsigned int presentOutputs(void)
{
    return LCD_BIT | (hdmiConnected() ? HDMI_BIT : 0u);
}

struct FM_ScreenCapabilities FM_Screen_providerCapabilities(void)
{
    struct FM_ScreenCapabilities capabilities = {1, 1, X70_COMPOSITOR_OVERLAYS, 0, 0, 1, 0};
    capabilities.hdmi_connected = hdmiConnected() != 0;
    return capabilities;
}

bool FM_Screen_providerOutputs(struct FM_ScreenOutputs *out)
{
    out->present = presentOutputs();
    out->active = FM_DisplayEngine_selected() ? FM_SCREEN_LCD : FM_SCREEN_HDMI;
    out->hdmi_connected = hdmiConnected() != 0;
    return true;
}

uint32_t FM_Screen_providerRevision(void)
{
    return screen_revision;
}

/* hooks.S calls this after the stock HDMI state store, on hdmi_task. */
void FM_Screen_stateStored(int previous, int current)
{
    if ((previous == 7) == (current == 7)) return;
    ++screen_revision;
    FM_ScreenChanged_emit();
}

struct FM_ScreenSession *FM_Screen_providerTake(FM_ScreenOutput output)
{
    struct FM_ScreenSession *session;
    if (output >= FM_SCREEN_OUTPUTS || !(presentOutputs() & (1u << output))) return 0;
    session = &sessions[output];
    if (session->held) return 0;
    session->held = 1;
    session->output = output;
    return session;
}

void FM_Screen_providerGive(struct FM_ScreenSession *session)
{
    unsigned int index = session->output;
    unsigned int i;
    if (index >= FM_SCREEN_OUTPUTS || &sessions[index] != session) return;
    if (index == FM_SCREEN_LCD)
        for (i = 0; i < X70_COMPOSITOR_OVERLAYS; ++i)
            if (layer_ids[i]) { x70_compositor_overlay_hide(i); layer_ids[i] = 0; }
    session->held = 0;
}

/* Layers are compositor overlays above the screen's owner (x70_compositor.h):
 * shown while a compositor session is active on the LCD. A layer id keeps its
 * overlay until hidden. HDMI scales graphics, so layers are LCD-only. */

static int overlayFor(uint32_t id, int claim)
{
    unsigned int i;
    for (i = 0; i < X70_COMPOSITOR_OVERLAYS; ++i)
        if (layer_ids[i] == id) return (int)i;
    if (!claim) return -1;
    /* From the window just above the owner's layer up: window 0, the top,
     * is stock's OSD window outside a session. */
    for (i = X70_COMPOSITOR_OVERLAYS; i-- > 0;)
        if (!layer_ids[i]) { layer_ids[i] = id; return (int)i; }
    return -1;
}

bool FM_Screen_providerShow(struct FM_ScreenSession *session,
                            const struct FM_ScreenLayer *layer, const void *pixels)
{
    int overlay;
    if (session->output != FM_SCREEN_LCD || !session->held) return false;
    overlay = overlayFor(layer->id, 1);
    if (overlay < 0) return false;
    if (x70_compositor_overlay_show((unsigned int)overlay, pixels, layer->width * 4u,
                                    (int)layer->x, (int)layer->y, layer->width, layer->height,
                                    layer->opacity * 128u / 100u)) {
        layer_ids[overlay] = 0;
        return false;
    }
    return true;
}

bool FM_Screen_providerHide(struct FM_ScreenSession *session, uint32_t layer)
{
    int overlay = overlayFor(layer, 0);
    if (session->output != FM_SCREEN_LCD || overlay < 0) return false;
    x70_compositor_overlay_hide((unsigned int)overlay);
    layer_ids[overlay] = 0;
    return true;
}

bool FM_Screen_providerScanningOut(const void *pixels)
{
    return x70_compositor_scanout_uses(pixels) != 0;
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
