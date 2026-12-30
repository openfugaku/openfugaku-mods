#include "assets.h"
#include "Confirmation.h"
#include "MenuStack.h"
#include "custom_wb.h"
#include "focus_area.h"
#include "fm_menu_revision.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#ifdef FM_MENU_my_menu
#include "my_menu_views.h"
#endif
#endif
#include "input_profile.h"
#include "session_platform.h"
#include "q_menu.h"
#include "root.h"
#include "session.h"
#include "shooting_layer.h"
#include "overlay.h"
#include "fm_focal_host.h"
#include "focal_ui.h"

static const struct Focalized_Overlay *registered_overlays[4];
static unsigned int overlay_count;

static const struct Focalized_Overlay *visible_overlay(void)
{
    for (unsigned int i = overlay_count; i > 0; --i)
        if (registered_overlays[i - 1]->shown()) return registered_overlays[i - 1];
    return 0;
}
static unsigned int overlay_layer;

unsigned int Focalized_overlayLayer(void)
{
    return overlay_layer;
}

int Focalized_overlayHidesStock(void)
{
    return Focalized_overlayShown() && !FM_FocalHost_failed() && !FM_FocalHost_tearingDown() &&
        FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_RUNNING;
}

int Focalized_overlayRegister(const struct Focalized_Overlay *overlay)
{
    if (!overlay || !overlay->shown || !overlay->component ||
        overlay_count == sizeof registered_overlays / sizeof registered_overlays[0]) return -1;
    for (unsigned int i = 0; i < overlay_count; ++i)
        if (registered_overlays[i] == overlay) return -1;
    if (!overlay_count &&
        Focalized_sessionPlatformReserveStockDisplay(Focalized_overlayHidesStock)) return -1;
    registered_overlays[overlay_count++] = overlay;
    FM_FocalHost_changed();
    return 0;
}

int Focalized_overlayShown(void)
{
    return visible_overlay() != 0;
}

int Focalized_overlayCoversRecordScreen(void)
{
    const struct Focalized_Overlay *overlay = visible_overlay();
    return overlay && overlay->covers_record_screen && overlay->covers_record_screen();
}

int Focalized_overlayKey(unsigned int key, unsigned int phase)
{
    const struct Focalized_Overlay *visible = visible_overlay();
    if (visible && visible->key && visible->key(key, phase)) return 1;
    for (unsigned int i = overlay_count; i > 0; --i) {
        const struct Focalized_Overlay *overlay = registered_overlays[i - 1];
        if (overlay != visible && !overlay->shown() && overlay->key && overlay->key(key, phase))
            return 1;
    }
    return 0;
}

void Focalized_overlayComponent(void)
{
    const struct Focalized_Overlay *overlay = visible_overlay();
    if (overlay) {
        FOCAL_KEYED((uintptr_t)overlay) { overlay->component(); }
    }
}

/* BACK at the menu's first page. */
static void Focalized_Root_menuClosed(void *context)
{
    (void)context;
    Focalized_sessionAppDelegate.exit(FOCALIZED_APP_EXIT_DISMISS, 0);
}

/* The session keeps stock's own cursor near the row the menu shows. */
static void Focalized_Root_menuSelected(void *context, FM_MenuId row, uint32_t option, int rail)
{
    (void)context;
#ifdef FM_MENU_my_menu
    Focalized_myMenuSelected(row, rail);
#endif
    Focalized_sessionStockSelect(row, option, rail);
}

/* The keys the menu leaves to stock: PLAYBACK leaves the menu for the
 * playback controller it opens. Q does nothing in the menu. */
static int Focalized_Root_menuKey(void *context, unsigned int key)
{
    (void)context;
#ifdef FM_MENU_my_menu
    if (Focalized_myMenuKey(context, key)) return 1;
#endif
    switch (key) {
    case FOCALIZED_KEY_PLAYBACK:
        Focalized_sessionAppDelegate.exit(FOCALIZED_APP_EXIT_PLAYBACK, 0);
        return 0;
    case FOCALIZED_KEY_QUICK_MENU_RELEASE:
    case FOCALIZED_KEY_QUICK_MENU:
        return 1;
    default:
        return 0;
    }
}

/* A warm app keeps its state while its session is closed but draws nothing,
 * as it did before the row: its layer's opacity follows the session. */
static int place_app(void *state, uint16_t layer, double now_ms)
{
    (void)state;
    (void)now_ms;
    Focal_setLayerOpacity(layer, Focalized_SessionState() == FOCALIZED_SESSION_CLOSED ?
                                     0.0f : 1.0f);
    return 0;
}

/* The app's own layer, laid out again only when its props or the
 * environment change: layouts of the rest of the screen, such as stock OSD
 * captures, do not declare it again, and opening a kept menu lays nothing out
 * (X-E2S: 150-450 ms for each layout of the whole menu). An app that reads
 * stock's values as it is laid out is laid out on each frame while shown: a
 * closing app too, without which Q pressed as the menu closes keeps the
 * menu's records. */
struct Focalized_RootAppProps {
    enum Focalized_AppChoice app;
    uint32_t opening;
    struct Focalized_AppOpening open;
    FM_MenuRevision menu_revision;
    enum Focalized_CustomWbView custom_wb_view;
    unsigned int focus_area_revision;
};

static void Focalized_RootApp(struct Focalized_RootAppProps p)
{
    if (p.app == FOCALIZED_APP_MENU) {
        FOCAL_COMPONENT(Focalized_RootApp) {
            uint32_t *opening = FOCAL_STATE(uint32_t);
            if (opening && *opening != p.opening) {
                *opening = p.opening;
                /* A replacement menu has new layer IDs. Let its first
                 * list claim focus before the old layers retire. */
                if (!Focalized_overlayShown()) Focal_restoreFocus(0, 0);
            }
        }
    }
    FOCAL_KEYED(p.opening) {
        if (p.app == FOCALIZED_APP_MENU) {
#ifdef FM_MENU_my_menu
            Focalized_myMenuConfigure();
#endif
            MENU_STACK(.root = p.open.root, .path = p.open.path,
                       .path_count = p.open.depth, .focused = p.open.row,
                       .option = p.open.option, .rail = p.open.tab_rail != 0,
                       .close_picker = p.open.close_picker,
                       .closed = Focalized_Root_menuClosed,
                       .selected = Focalized_Root_menuSelected,
                       .app_key = Focalized_Root_menuKey);
        } else if (p.app == FOCALIZED_APP_Q)
            FOCALIZED_Q_APP(.delegate = &Focalized_sessionAppDelegate);
    }
}
FOCAL_MEMOIZABLE(Focalized_RootApp, struct Focalized_RootAppProps)

/* The screens sit side by side in a row, each the size of the screen: the
 * app (the menu or Q), then the REC display. The row is shifted so the shown
 * screen is on screen; the other stays laid out off-screen, so a warm app
 * keeps its state and opens at once. The banner host floats over both. */
void Focalized_Root(struct Focalized_RootProps p)
{
    FOCAL_COMPONENT(Focalized_Root) {
        FOCAL_THEME(Focalized_theme()) {
            Clay_Dimensions size = Focal_screenSize();
            CLAY(FOCAL_ID("focalized-screens"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(size.width),
                                      CLAY_SIZING_FIXED(size.height)}},
                .clip = {.horizontal = true, .vertical = true,
                         .childOffset = {p.shown ? 0.0f : -size.width, 0.0f}},
            }) {
                Clay_ElementId app = FOCAL_ID("focalized-app");
                Focal_own(app.id, 0, 0, place_app, 0);
                FOCAL_LAYER(app,
                            .layout = {.sizing = {CLAY_SIZING_FIXED(size.width),
                                                  CLAY_SIZING_FIXED(size.height)}})
                {
                    /* Closed, a kept menu laid out with these props stays
                     * as it is. One whose layout was cleared (a language
                     * change, glyphs it estimated arriving) is laid out here
                     * rather than at MENU. */
                    const struct Focalized_RootAppProps props = {
                        .app = p.app,
                        .opening = p.opening,
                        .open = p.open,
                        /* FM_MenuChanged schedules a root layout. Its menu
                         * layer must also read the new tree before its retained
                         * rows can take focus or dispatch actions. */
                        .menu_revision = p.app == FOCALIZED_APP_MENU ? FM_Menu_revision() : 0,
                        /* The standalone WB wheel is a one-page app. Its retained
                         * layout must follow the native calibration state too. */
                        .custom_wb_view = Focalized_customWbView ? Focalized_customWbView() :
                            FOCALIZED_CWB_NONE,
                        /* Focus Area draws its grid once Fuji's controller
                         * is up, and moves it with each native key. */
                        .focus_area_revision = Focalized_focusAreaRevision ?
                            Focalized_focusAreaRevision() : 0,
                    };
                    FOCAL_LAYER_MEMO_EVERY_PASS(
                        FOCAL_ID("focalized-app-content"), Focalized_RootApp, &props,
                        p.reads_stock,
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
                }
                if (Focalized_shootingLayerShown()) Focalized_ShootingLayer();
            }
            Focalized_BannerHost();
            if (Focalized_overlayShown()) {
                Clay_ElementId overlay = FOCAL_ID("focalized-overlay");
                overlay_layer = overlay.id;
                Focal_prioritizeLayer(overlay.id);
                /* Clay lays out floating roots in z order. Resolve the full
                 * screen before its dialog centers on this input scope. */
                FOCAL_LAYER(overlay,
                    .layout = {.sizing = {CLAY_SIZING_FIXED(size.width),
                                          CLAY_SIZING_FIXED(size.height)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = FOCAL_CONFIRMATION_Z - 1}) {
                    Focalized_overlayComponent();
                }
            } else overlay_layer = 0;
        }
    }
}
