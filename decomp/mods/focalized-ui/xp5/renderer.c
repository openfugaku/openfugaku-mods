/* RENDERER on X-Processor 5 bodies: who paints the app's pages.
 *
 * PROCESSOR (the default) is the pictures provider's own way: strips
 * painted by the software drawer and handed to stock as pictures.
 * GRAPHICS UNIT gives every shown page to the provider's presenter over the
 * camera's graphics unit (lib/focal/runtime-pictures/gpu): the same batch,
 * drawn by Focal's GL renderer onto stock's output in a kept GLES session.
 *
 * The choice is a wish. A page the unit does not take, or gives up (the
 * driver's memory below the session's demand, a failed call, an output the
 * session cannot draw on, stock switching the camera off), is painted by
 * the processor from there on, whole, for as long as it is shown; the next
 * showing asks the unit again. The DIAGNOSTICS row says who paints now, how
 * often the unit refused and at which step last.
 *
 * The row is on the FUJIMOD page and saved in the "focal_renderer" section
 * of FUJIMOD/SETTINGS.JSN ({"renderer": "processor" | "graphics_unit"}). A
 * change with the app open takes the open page at its next layout.
 * Emulator only so far: the row has not run on a camera. */
#include <stdint.h>
#include "fm_action_declare.h"
#include "fm_gpu_session.h"
#include "fm_json_choices.h"
#include "fm_menu_declare.h"
#include "focal_runtime_pictures.h"
#include "focal_runtime_pictures_gpu.h"
#include "x70_json.h"
#include "x70_lifetime.h"
#include "x70_settings.h"
#include "xp5_renderer.h"
#include "xp5_text.h"

struct Focalized_Xp5RendererState Focalized_xp5RendererState = {.start_status = 0x7fffffff};

static char settings_buffer[48];

static void publish(void)
{
    const int unit = Focalized_xp5RendererState.graphics_unit;
    Focal_RuntimePictures_setPresenter(unit ? &Focal_RuntimePicturesGpu_presenter : 0);
    /* The unit's session outlives a hidden page while the unit is chosen
     * and the image stays; PROCESSOR gives it and its memory back at once. */
    Focal_RuntimePicturesGpu_keep(unit && !Focalized_xp5RendererState.retreated);
}

/* The image is being taken back (the SD card loader's retreat, a teardown):
 * the kept session ends before the runtime's own stop, which was held
 * earlier and therefore runs later, and no later hide keeps one. */
static int retreat(void *unused)
{
    (void)unused;
    Focalized_xp5RendererState.retreated = 1;
    ++Focalized_xp5RendererState.retreats;
    Focal_RuntimePicturesGpu_keep(0);
    return 0;
}

static const char *const saved_names[] = {"processor", "graphics_unit"};
static const struct FM_JsonChoice saved_fields[] = {
    {"renderer", saved_names, sizeof saved_names / sizeof saved_names[0], 0, 0},
};

static int decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int choice = 0;
    if (x70_json_parse(&json, text, length, tokens, 3) < 0 ||
        FM_JsonReadChoices(&json, saved_fields, 1, &choice) < 0)
        return -22;
    Focalized_xp5RendererState.graphics_unit = choice != 0;
    publish();
    ++Focalized_xp5RendererState.decodes;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    const int choice = Focalized_xp5RendererState.graphics_unit != 0;
    ++Focalized_xp5RendererState.encodes;
    return FM_JsonWriteChoices(writer, saved_fields, 1, &choice);
}

X70_SHARED static struct x70_settings_file renderer_settings =
    X70_SETTINGS_SECTION("focal_renderer", decode, encode, settings_buffer, sizeof settings_buffer, 0);

int Focalized_xp5RendererKnown(void)
{
    if (Focalized_xp5RendererState.start_status < 0) return 1;
    return Focalized_xp5RendererState.start_status != 0x7fffffff &&
        x70_settings_load_status(&renderer_settings) != 0;
}

static void renderer_changed(uint32_t item, int value)
{
    (void)item;
    Focalized_xp5RendererState.graphics_unit = value != 0;
    ++Focalized_xp5RendererState.changes;
    publish();
}

static const struct FM_ActionChoiceDeclaration renderers[] = {
    {"PROCESSOR", 0, 0, "processor"},
    {"GRAPHICS UNIT", 1, 0, "graphics_unit"},
};
FM_ACTION(focalized_renderer, .label = "RENDERER", .value = &Focalized_xp5RendererState.graphics_unit,
          FM_CHOICES(renderers), .changed = renderer_changed, .settings = &renderer_settings);
/* After the mods' rows, before the HIDE FEATURES group (features.c): a row
 * after a group's rows would read as one of them. */
FM_MENU(focalized_renderer, VALUE(focalized_renderer));
FM_MENU_ATTACH(focalized_renderer, IN(fujimod_page), ORDER(900));

void Focalized_xp5RendererStart(void)
{
    if (Focalized_xp5RendererState.start_status != 0x7fffffff) return;
    Focalized_xp5RendererState.hold = x70_lifetime_hold(retreat, 0);
    /* Not held: nothing would end a kept session when the image goes, so
     * none is kept. */
    if (Focalized_xp5RendererState.hold <= 0) Focalized_xp5RendererState.retreated = 1;
    Focalized_xp5RendererState.start_status = x70_settings_start(&renderer_settings, 300);
}

void Focalized_xp5RendererText(struct FM_Text *out)
{
    const struct Focal_RuntimePicturesState *pictures = &Focal_RuntimePictures_state;
    const struct Focal_RuntimePicturesGpuState *unit = &Focal_RuntimePicturesGpu_state;
    struct Focalized_Xp5Text text;
    out->resource = 0;
    text = Focalized_xp5TextInto(out->utf8, sizeof out->utf8);
    Focalized_xp5TextPut(&text, pictures->presenting ? "UNIT" : "PROCESSOR");
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextNumber(&text, pictures->presenter_refused);
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextPut(&text, unit->last_step ? FM_GpuSession_stepName(unit->last_step) : "NONE");
}
