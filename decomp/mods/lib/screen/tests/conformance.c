#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "target/fm_screen_provider.h"

struct FM_ScreenSession {
    int used;
};

static struct FM_ScreenCapabilities capabilities = {1, 1, 4, 1, 1, 1, 1};
static struct FM_ScreenSession session_storage;
static int takes, gives, shows, hides, opacities, presents, readbacks, freezes;
static int refuse_take;
static unsigned int last_layer, last_reached;
static uint8_t last_opacity;
static int changes;
static FM_ScreenPresented last_presented;

static void on_changed(void)
{
    ++changes;
}
FM_ON(FM_ScreenChanged, on_changed);

static void on_presented(const FM_ScreenPresented *event)
{
    last_presented = *event;
}
FM_ON(FM_ScreenPresented, on_presented);

struct FM_ScreenCapabilities FM_Screen_providerCapabilities(void)
{
    return capabilities;
}

bool FM_Screen_providerOutputs(struct FM_ScreenOutputs *out)
{
    out->present = 3;
    out->active = FM_SCREEN_LCD;
    out->hdmi_connected = 1;
    return true;
}

uint32_t FM_Screen_providerRevision(void)
{
    return 2;
}

struct FM_ScreenSession *FM_Screen_providerTake(FM_ScreenOutput output)
{
    assert(output == FM_SCREEN_LCD);
    if (refuse_take) return 0;
    ++takes;
    return &session_storage;
}

void FM_Screen_providerGive(struct FM_ScreenSession *session)
{
    assert(session == &session_storage);
    ++gives;
}

bool FM_Screen_providerShow(struct FM_ScreenSession *session,
                            const struct FM_ScreenLayer *layer, const void *pixels)
{
    (void)pixels;
    assert(session == &session_storage);
    last_layer = layer->id;
    ++shows;
    return true;
}

bool FM_Screen_providerHide(struct FM_ScreenSession *session, uint32_t layer)
{
    (void)session;
    last_layer = layer;
    ++hides;
    return true;
}

bool FM_Screen_providerOpacity(struct FM_ScreenSession *session, uint8_t percent)
{
    (void)session;
    last_opacity = percent;
    ++opacities;
    return true;
}

bool FM_Screen_providerPresent(struct FM_ScreenSession *session,
                               const struct FM_ScreenFrame *frame, uint32_t *reached)
{
    (void)session;
    last_reached = frame->id;
    if (reached) *reached = frame->id;
    ++presents;
    return true;
}

bool FM_Screen_providerReadback(struct FM_ScreenReadback *out)
{
    out->width = 720;
    out->height = 480;
    ++readbacks;
    return true;
}

bool FM_Screen_providerFreeze(struct FM_ScreenSession *session)
{
    (void)session;
    ++freezes;
    return true;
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

int main(void)
{
    struct FM_ScreenCapabilities caps;
    struct FM_ScreenOutputs outputs;
    struct FM_ScreenLayer layer = {7, 0, 0, 720, 480, 50};
    struct FM_ScreenFrame frame = {9, 720, 480, 1440, 0};
    struct FM_ScreenReadback readback = {0, 0, 1440, 0};
    uint8_t pixels[16];
    FM_ScreenSession *session;
    uint32_t reached = 0;

    assert(FM_Screen_capabilities(&caps));
    assert(caps.outputs && caps.layers == 4 && caps.session);
    assert(!FM_Screen_capabilities(0));

    assert(FM_Screen_outputs(&outputs));
    assert(outputs.present == 3 && outputs.hdmi_connected);
    assert(!FM_Screen_outputs(0));

    assert(!FM_Screen_take(FM_SCREEN_OUTPUTS));
    session = FM_Screen_take(FM_SCREEN_LCD);
    assert(session == &session_storage && takes == 1);
    refuse_take = 1;
    assert(!FM_Screen_take(FM_SCREEN_LCD));
    refuse_take = 0;

    assert(FM_Screen_show(session, &layer, pixels) && shows == 1 && last_layer == 7);
    assert(!FM_Screen_show(session, 0, pixels));
    assert(!FM_Screen_show(0, &layer, pixels));
    assert(!FM_Screen_show(session, &layer, 0));
    layer.opacity = 101;
    assert(!FM_Screen_show(session, &layer, pixels));
    layer.opacity = 50;

    assert(FM_Screen_hide(session, 7) && hides == 1);
    assert(!FM_Screen_hide(session, 0));
    assert(!FM_Screen_hide(0, 7));

    assert(FM_Screen_opacity(session, 60) && opacities == 1 && last_opacity == 60);
    assert(!FM_Screen_opacity(session, 101));
    assert(!FM_Screen_opacity(0, 60));

    frame.pixels = pixels;
    assert(FM_Screen_present(session, &frame, &reached) && presents == 1);
    assert(reached == 9);
    assert(!FM_Screen_present(session, 0, &reached));
    frame.pixels = 0;
    assert(!FM_Screen_present(session, &frame, &reached));
    frame.pixels = pixels;
    assert(!FM_Screen_present(0, &frame, &reached));

    readback.pixels = pixels;
    assert(FM_Screen_readback(&readback) && readbacks == 1);
    readback.pitch = 0;
    assert(!FM_Screen_readback(&readback));
    readback.pitch = 1440;
    assert(!FM_Screen_readback(0));

    assert(FM_Screen_freeze(session) && freezes == 1);
    assert(!FM_Screen_freeze(0));
    FM_Screen_unfreeze(session);
    FM_Screen_unfreeze(0);

    FM_Screen_give(session);
    assert(gives == 1);
    FM_Screen_give(0);
    assert(gives == 1);

    FM_ScreenChanged_emit();
    assert(changes == 1);
    FM_ScreenPresented_emit(&(FM_ScreenPresented){9, FM_SCREEN_LCD});
    assert(last_presented.frame == 9 && last_presented.output == FM_SCREEN_LCD);
    return 0;
}
