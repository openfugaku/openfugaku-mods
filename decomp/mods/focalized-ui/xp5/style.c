/* MENU STYLE on X-Processor 5 bodies, and the way from the app to stock's
 * own menu.
 *
 * As on the X70 (lib/menu-setup preferences.c), MENU STYLE chooses what
 * MENU/OK opens at the shooting display: FUJIMOD, the app (the default), or
 * STOCK, stock's own menu. It is saved where the X70 saves it, the "menu"
 * section of FUJIMOD/SETTINGS.JSN on the SD card ({"style": "fujimod" |
 * "stock"}, the schema's codec, so a style or QUICK START another build
 * saved there is kept). Its row is on the FUJIMOD page, which the
 * projection (lib/menu-projection/xp5) also puts into stock's own menu
 * (FUJIMOD > MOD SETTINGS): with MENU STYLE STOCK the
 * row is still reachable, in stock's menu. The X70 shows the row in
 * stock's SET-UP; on this generation the FUJIMOD page is the only place a
 * mod's row reaches stock's menu.
 *
 * Choosing STOCK inside the app closes the app and opens stock's menu, as
 * the X70's switch to STOCK hands the open menu to stock. STOCK MENU, a
 * command on the same page, does that once and keeps the style. Stock's
 * menu is opened the way a user opens it: by a MENU/OK press and release
 * posted to stock (FM_Input_keyToStock), after the app has closed and the
 * user's own MENU/OK is up, and let through the app's key filter once.
 *
 * Nothing here runs from a boot handler: an image the SD card bundle
 * delivers runs those on a small stack of its own, where starting the
 * settings' timer thread or the card worker would stop the camera. The
 * section starts at the camera part's first display update, on stock's UI
 * task (camera.c). Until its first read has finished, MENU/OK is stock's.
 * Emulator only so far: nothing here has run on a camera. */
#include <stdint.h>
#include "fm_action_declare.h"
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_menu_declare.h"
#include "fm_stock_menu_mode.h"
#include "fm_stock_menu_tree.h"
#include "fm_tasks.h"
#include "fm_focal_host.h"
#include "session.h"
#include "session_internal.h"
#include "shooting_layer.h"
#include "x70_settings.h"
#include "xp5_glyphs.h"
#include "xp5_prewarm.h"
#include "xp5_style.h"
#include "../../lib/settings/generated/menu.generated.h"

struct Focalized_Xp5StyleState Focalized_xp5StyleState = {.fujimod = 1, .start_status = 0x7fffffff};

static uint32_t running_task(void)
{
    struct FM_TaskRunning running = {0};
    return FM_Tasks_current(&running) ? (uint32_t)running.task : 0u;
}

/* ---- The saved style ---------------------------------------------------- */

/* MENU STYLE's value: 1 FUJIMOD, 0 STOCK. */
static int style_value = 1;
/* What the section holds: a style this build does not offer (another
 * build's) is kept until a choice here replaces it, and so is QUICK START. */
static settings_menu_t saved = {.style = SETTINGS_MENU_STYLE_FUJIMOD};
static char settings_buffer[96];

static void publish(int fujimod)
{
    style_value = fujimod;
    Focalized_xp5StyleState.fujimod = (uint32_t)fujimod;
}

static int decode(const char *text, int length)
{
    settings_menu_t candidate;
    if (json_parse_settings_menu_with_len(text, (size_t)length, &candidate))
        return -22;
    if (candidate.style == SETTINGS_MENU_STYLE_UNSET)
        candidate.style = SETTINGS_MENU_STYLE_FUJIMOD;
    saved = candidate;
    /* As on the X70, a style this build does not offer is STOCK. */
    publish(candidate.style == SETTINGS_MENU_STYLE_FUJIMOD);
    ++Focalized_xp5StyleState.decodes;
    Focalized_xp5StyleState.decode_task = running_task();
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    ++Focalized_xp5StyleState.encodes;
    Focalized_xp5StyleState.encode_task = running_task();
    return json_emit_settings_menu(&saved, 0, writer);
}

X70_SHARED static struct x70_settings_file style_settings =
    X70_SETTINGS_SECTION("menu", decode, encode, settings_buffer, sizeof settings_buffer, 0);

/* Read: 1 once the section was decoded or its document cannot be read (no
 * SD card, a damaged file: FUJIMOD, the default, stands), 0 before. */
static int style_known(void)
{
    if (Focalized_xp5StyleState.start_status < 0) return 1;
    return Focalized_xp5StyleState.start_status != 0x7fffffff &&
        x70_settings_load_status(&style_settings) != 0;
}

int Focalized_xp5StyleFujimod(void) { return style_value != 0; }
int Focalized_xp5StyleKnown(void) { return style_known(); }

/* ---- Stock's menu for the app ------------------------------------------- */

enum { WANT_NONE, WANT_CLOSE, WANT_POST };
static int stock_menu_wanted;
/* A press of MENU/OK is down (the filters' result observer). */
static int menu_down;
/* MENU/OK presses the app's filter leaves to stock: the one posted. */
static int presses_to_pass;
/* An entry the app took and has not opened yet: 1 taken, 2 the session
 * left CLOSED for it. */
static int entering;

static void post_stock_menu(void)
{
    if (stock_menu_wanted != WANT_POST || menu_down ||
        READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED)
        return;
    stock_menu_wanted = WANT_NONE;
    presses_to_pass = 1;
    if (FM_Input_keyToStock(FM_InputKey_MENU_OK)) {
        presses_to_pass = 0;
        ++Focalized_xp5StyleState.stock_menu_refused;
        return;
    }
    ++Focalized_xp5StyleState.stock_menu_posted;
}

static void ask_stock_menu(void)
{
    ++Focalized_xp5StyleState.stock_menu_asked;
    stock_menu_wanted = WANT_CLOSE;
    FM_FocalHost_schedule();
}

void Focalized_xp5StockMenuAsk(void) { ask_stock_menu(); }

static void observe_key(unsigned int code, unsigned int operation, unsigned int phase, int consumed)
{
    (void)operation;
    (void)consumed;
    if (FM_Input_keyRole(code) != FM_InputKey_MENU_OK || phase == FM_INPUT_KEY_REPEAT) return;
    menu_down = phase == FM_INPUT_KEY_PRESS;
    if (!menu_down) post_stock_menu();
}

void Focalized_xp5StyleStep(void)
{
    const enum Focalized_SessionState phase = READ(Focalized_sessionPhase);
    if (entering) {
        /* The entry took MENU/OK; an app that fails before it is open
         * leaves the user stock's menu in its place. */
        if (phase == FOCALIZED_SESSION_OPEN) {
            entering = 0;
        } else if (phase != FOCALIZED_SESSION_CLOSED) {
            entering = 2;
        } else if (FM_FocalHost_failed() || session_error) {
            entering = 0;
            ++Focalized_xp5StyleState.late_failures;
            ask_stock_menu();
        } else if (entering == 2) {
            entering = 0;
        }
    }
    if (stock_menu_wanted == WANT_CLOSE) {
        if (phase != FOCALIZED_SESSION_CLOSED && phase != FOCALIZED_SESSION_CLOSING)
            Focalized_sessionReleaseToStock();
        stock_menu_wanted = WANT_POST;
    }
    if (stock_menu_wanted == WANT_POST) {
        /* One more step once the session has closed. */
        if (phase != FOCALIZED_SESSION_CLOSED) FM_FocalHost_schedule();
        else post_stock_menu();
    }
}

/* ---- MENU/OK ------------------------------------------------------------- */

struct Focalized_Xp5CameraState {
    uint32_t updates, registered;
    int32_t session_result, register_result;
};
extern struct Focalized_Xp5CameraState Focalized_xp5CameraState;

static int to_stock(uint32_t *reason)
{
    ++*reason;
    ++Focalized_xp5StyleState.to_stock;
    return 0;
}

static int movie_mode(void)
{
    enum FM_StockMenuRoot mode = FM_STOCK_MENU_SHOOTING;
    return FM_StockMenu_modeRoot(&mode) == 1 && mode == FM_STOCK_MENU_MOVIE;
}

int Focalized_xp5MenuKeyOpens(int at_rest)
{
    struct Focalized_Xp5StyleState *state = &Focalized_xp5StyleState;
    enum FM_FocalDisplayState display;
    if (presses_to_pass) {
        presses_to_pass = 0;
        return to_stock(&state->posted_press);
    }
    if (!at_rest) return to_stock(&state->elsewhere);
    /* The app is the still menu (menu_root.c). With the camera set to
     * movies stock's shooting screen word reads "at rest" as for stills,
     * and stock's MENU/OK opens its movie menu, with other tabs: stock's. */
    if (movie_mode()) return to_stock(&state->movie);
    if (!style_value) return to_stock(&state->style_stock);
    /* A language whose rows the app would leave blank: stock's menu, as
     * with MENU STYLE STOCK. The next MENU/OK after the language is back
     * to one the app draws opens the app again. */
    if (Focalized_xp5ComplexScript()) return to_stock(&state->complex_script);
    if (!style_known()) return to_stock(&state->not_loaded);
    if (!Focalized_xp5CameraState.registered || Focalized_xp5CameraState.register_result)
        return to_stock(&state->unregistered);
    /* What the session would refuse by dropping the key, stock gets: the
     * display in standby, being torn down or failed, or shown elsewhere. */
    if (!FM_FocalHost_contextUsable() || FM_FocalHost_tearingDown())
        return to_stock(&state->standby);
    Focalized_sessionRetryRuntime();
    display = FM_FocalHost_displayState();
    if (display == FM_FOCAL_DISPLAY_FAILED || display == FM_FOCAL_DISPLAY_CLOSING ||
        !(FM_FocalHost_givenToStock() || Focalized_shootingLayerShown()))
        return to_stock(&state->display);
    /* Stock may have changed settings since the app was last open (a dial,
     * stock's own menu): the rows are read afresh. Before the mount, whose
     * layout then reads them once for the opening; after it the first
     * frame read every row a second time. (An app still at its start, the
     * one made ready ahead, was laid out earlier and reads them again.) */
    FM_StockMenuTree_serve(1);
    /* The app mounts now, as the session would: storage too short for it
     * leaves the key to stock instead of to nobody. */
    Focalized_xp5AheadOpening();
    if (!FM_FocalHost_warmAtStart() && FM_FocalHost_mountWarm() < 0)
        return to_stock(&state->storage);
    Focalized_xp5HandoffRestore();
    ++state->opened;
    entering = 1;
    return 1;
}

/* ---- The rows ------------------------------------------------------------ */

static void style_changed(uint32_t item, int value)
{
    (void)item;
    saved.style = value ? SETTINGS_MENU_STYLE_FUJIMOD : SETTINGS_MENU_STYLE_STOCK;
    publish(value != 0);
    /* Chosen inside the app: stock's menu takes over, as on the X70. */
    if (!value && Focalized_sessionAppOpen()) ask_stock_menu();
}

static const struct FM_ActionChoiceDeclaration styles[] = {
    {"FUJIMOD", 1, 0, "fujimod"},
    {"STOCK", 0, 0, "stock"},
};
FM_ACTION(focalized_menu_style, .label = "MENU STYLE", .value = &style_value, FM_CHOICES(styles),
          .changed = style_changed, .settings = &style_settings);
/* Two places for one setting. Stock's own menu shows it on its FUJIMOD
 * entry, the projection of the FUJIMOD page's rows: first there, so the
 * projection always has room for it. The app shows it where the other
 * Focal bodies keep it, at the end of SET UP, and not on its FUJIMOD page:
 * the projection reads the declarations, not the row's status. */
enum FM_MenuStatus Focalized_xp5StockSide(void)
{
    return Focalized_sessionAppOpen() ? FM_MenuStatus_HIDDEN : FM_MenuStatus_ENABLED;
}

FM_MENU(focalized_menu_style, VALUE(focalized_menu_style, STATUS(Focalized_xp5StockSide)));
FM_MENU_ATTACH(focalized_menu_style, IN(fujimod_page), ORDER(0));
FM_MENU(focalized_setup_menu_style, VALUE(focalized_menu_style));
FM_MENU_ATTACH(focalized_setup_menu_style, IN(setup), ORDER(0));

/* STOCK MENU: only while the app is open (in stock's own menu, where the
 * projection shows it too, it is refused and does nothing). */
static int stock_menu_enabled(uint32_t item)
{
    (void)item;
    return Focalized_sessionAppOpen();
}

static void stock_menu_run(uint32_t item)
{
    (void)item;
    if (Focalized_sessionAppOpen()) ask_stock_menu();
}

FM_ACTION(focalized_stock_menu, .label = "STOCK MENU", .run = stock_menu_run,
          .enabled = stock_menu_enabled);
FM_MENU(focalized_stock_menu, COMMAND(focalized_stock_menu, STATUS(Focalized_xp5StockSide)));
FM_MENU_ATTACH(focalized_stock_menu, IN(fujimod_page));
/* In the app, next to MENU STYLE: the way to stock's menu for once. */
FM_MENU(focalized_setup_stock_menu, COMMAND(focalized_stock_menu));
FM_MENU_ATTACH(focalized_setup_stock_menu, IN(setup), ORDER(1));

/* ---- Start ---------------------------------------------------------------- */

void Focalized_xp5StyleStart(void)
{
    if (Focalized_xp5StyleState.start_status != 0x7fffffff) return;
    (void)FM_Input_keyFilterResultRegister(observe_key);
    Focalized_xp5StyleState.start_task = running_task();
    Focalized_xp5StyleState.start_status = x70_settings_start(&style_settings, 300);
}
