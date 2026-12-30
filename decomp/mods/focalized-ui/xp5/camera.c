/* Focalized UI on an X-Processor 5 camera. Nothing here starts from a boot
 * handler: an image delivered by the SD card bundle runs those on a small
 * stack of its own, and a run that writes the image into a running camera
 * calls no initializer at all. The first end of a stock display update
 * registers the session and the app with the Focal runtime, which creates
 * no task and posts nothing, and starts MENU STYLE's settings section (its
 * timer thread and SD card worker are created there, on stock's UI task);
 * every later one asks stock how a setting change taken in the menu ended
 * (the menu reads its rows again once stock decided one) and serves the
 * pictures provider.
 * Emulator only so far: nothing here has run on a camera. */
#include <stdint.h>
#include "fm_stock_display_screen.h"
#include "focal_latin_font.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_runtime_pictures.h"
#include "focal_runtime_pictures_icons.h"
#include "fm_stock_menu_tree.h"
#include "runtime_app.h"
#include "session.h"
#include "xp5_diagnostics.h"
#include "xp5_glyphs.h"
#include "xp5_prewarm.h"
#include "xp5_renderer.h"
#include "xp5_style.h"

/* Read by checks and emulator runs. */
struct Focalized_Xp5CameraState {
    uint32_t updates, registered;
    int32_t session_result, register_result;
};
struct Focalized_Xp5CameraState Focalized_xp5CameraState;
unsigned int Focalized_xp5StockUpdates;
/* The latest of those updates at which the app's pictures were shown. */
unsigned int Focalized_xp5PicturesShownUpdate;

/* The Focal host's storage (mod.json; Focalized_runtimeApp names it). */
uint64_t Focalized_xp5Storage[FOCALIZED_XP5_RUNTIME_STORAGE / 8] __attribute__((aligned(16)));

/* The menu tree's inner provider, stock's own menu (menu_root.c). */
void Focalized_xp5MenuRegister(void);
/* The watch on stock leaving the shooting display (session.c). */
int Focalized_xp5StockWatchStart(void);

static struct Focal_RuntimePicturesConfig pictures;

void FM_StockDisplay_updateEnd(void)
{
    struct Focalized_Xp5CameraState *state = &Focalized_xp5CameraState;
    ++state->updates;
    ++Focalized_xp5StockUpdates;
    if (state->registered && !FM_FocalHost_displayHidden())
        Focalized_xp5PicturesShownUpdate = Focalized_xp5StockUpdates;
    if (!state->registered) {
        pictures = (struct Focal_RuntimePicturesConfig){
            .glyphs = focal_latin_font_glyphs,
            .glyph_count = focal_latin_font_glyph_count,
            .pages = focal_latin_font_pages,
            .pages_bytes = focal_latin_font_pages_bytes,
            .strip_rows = FOCALIZED_XP5_STRIP_ROWS,
            .layer = 0,
            .artwork = &Focal_RuntimePicturesIcons_artwork,
            /* Text in stock's own font once it is loaded (glyphs.c). */
            .glyph_source = Focalized_xp5GlyphSource(),
        };
        Focal_RuntimePictures_configure(&pictures);
        Focalized_xp5MenuRegister();
        state->session_result = Focalized_sessionRegister();
        state->register_result = state->session_result ? state->session_result
            : FM_FocalHost_attachPage(&Focalized_runtimeApp);
        /* After the runtime's key filter, so that it runs before it. */
        if (!state->register_result) state->register_result = Focalized_xp5StockWatchStart();
        state->registered = 1;
        /* RENDERER's section (renderer.c), then MENU STYLE's section and
         * MENU/OK's watch (style.c), here on stock's UI task and not from a
         * boot handler. */
        Focalized_xp5RendererStart();
        Focalized_xp5StyleStart();
        /* Stock's FUJIMOD entry and the features' saved set (features.c),
         * before stock's first menu lookup. */
        Focalized_xp5FeaturesStart();
        /* The DIAGNOSTICS page's start time and this task (diagnostics.c). */
        Focalized_xp5DiagStart();
    }
    if (state->register_result)
        return;
    /* A display update is one of stock's own UI messages: the moment to
     * ask, never a message of the app's own. */
    FM_StockMenuTree_serve(0);
    Focal_RuntimePictures_updateEnd();
    /* The first opening's work, ahead of it, while the camera is idle. */
    Focalized_xp5PrewarmUpdate();
}
