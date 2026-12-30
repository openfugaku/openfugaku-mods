/* Resident menu entry and state checks for the receive-by-sound page. */
#include "x70mod.h"
#include "xt20_receive_by_sound_page.h"

#if defined(XPP_TARGET_XT20_211_H) && \
    (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "xpp_audio_capture.h"

/* ---- the recipe side (recipes/receive.c), weak like any other mod ---- */
extern int recipes_receive_review(const uint8_t *payload, unsigned length) __attribute__((weak));
extern unsigned int recipes_receive_rows(void) __attribute__((weak));
extern int recipes_receive_row(unsigned int index, char *label, unsigned int label_capacity,
                               char *value, unsigned int value_capacity) __attribute__((weak));
extern const char *recipes_receive_name(void) __attribute__((weak));
extern int recipes_receive_import(void) __attribute__((weak));
extern int recipes_receive_review_url(const char *url, unsigned int length) __attribute__((weak));
extern int FM_RecipeQrScan_start(void) __attribute__((weak));

extern int xpp_menu_route_owned(void) __attribute__((weak));
extern int FM_XppFocal_closeMenu(void) __attribute__((weak));

static int linked(void)
{
#ifdef ACOUSTIC_TEST_SOURCE
    /* The test source bypasses capture. Keep its provider linked so the
     * common image audit can verify the provider's declared stock reads. */
    int (*volatile capture_provider)(void) = xpp_audio_capture_start;
    if (!capture_provider) return 0;
#endif
    return recipes_receive_review && recipes_receive_rows && recipes_receive_row &&
        recipes_receive_name && recipes_receive_import;
}

int FM_ReceiveBySound_available(void) { return linked(); }

unsigned char Focalized_xt20ReceiveOpened;

/* The timer only requests a frame. The open page owns the audio poll. */
void Focalized_xt20ReceiveTick(void)
{
    FM_FocalHost_schedule();
}

int FM_ReceiveBySound_open(void)
{
    return linked() && (Focalized_xt20ReceiveOpened || Focalized_xt20ReceiveOpenPage());
}

int FM_RecipeImport_qrAvailable(void)
{
    return linked() && FM_RecipeQrScan_start && recipes_receive_review_url;
}

/* Not inlined: it stays the one approved reader of the cold page's opener
 * (targets/xt20-211.json). */
__attribute__((noinline)) int FM_RecipeImport_open(int mode)
{
    return linked() && Focalized_xt20ReceiveOpenMode(mode);
}

/* A menu route's last press (Fn IMPORT RECIPE) asks before Focal has taken
 * the route's menu over; taking it over resets the page. The screen opens on
 * the first pass with Focal's page up and the route at rest. */
static int pending_mode = FM_RECIPE_IMPORT_NONE;

int FM_RecipeImport_openWhenShown(int mode)
{
    if (!linked()) return 0;
    pending_mode = mode;
    return 1;
}

void Focalized_xt20ReceiveBySoundPending(int menu_open, int shown)
{
    int mode = pending_mode;
    if (mode == FM_RECIPE_IMPORT_NONE) return;
    if (!menu_open) {
        pending_mode = FM_RECIPE_IMPORT_NONE;
        return;
    }
    if (!shown) return;
    pending_mode = FM_RECIPE_IMPORT_NONE;
    (void)FM_RecipeImport_open(mode);
}

int Focalized_xt20ReceiveBySoundActive(void)
{
    Focalized_xt20ReceiveProbe.open = Focalized_xt20ReceiveOpened;
    return Focalized_xt20ReceiveOpened != 0;
}

void Focalized_xt20ReceiveBySoundScreen(void)
{
    if (Focalized_xt20ReceiveOpened) Focalized_xt20ReceiveDrawPage();
}

int Focalized_xt20ReceiveBySoundKey(const struct Focal_Event *event)
{
    if (!Focalized_xt20ReceiveOpened) return 0;
    const int taken = Focalized_xt20ReceivePageKey(event);
    /* A button opened the menu only for this page: BACK leaves both. */
    if (event->kind == FOCAL_BACK && !Focalized_xt20ReceiveOpened && xpp_menu_route_owned &&
        xpp_menu_route_owned() && FM_XppFocal_closeMenu) (void)FM_XppFocal_closeMenu();
    return taken;
}

void Focalized_xt20ReceiveBySoundReset(void)
{
    if (Focalized_xt20ReceiveOpened) Focalized_xt20ReceiveClosePage();
}
#else

int FM_ReceiveBySound_available(void) { return 0; }
int FM_ReceiveBySound_open(void) { return 0; }
int FM_RecipeImport_qrAvailable(void) { return 0; }
int FM_RecipeImport_open(int mode)
{
    (void)mode;
    return 0;
}
int FM_RecipeImport_openWhenShown(int mode)
{
    (void)mode;
    return 0;
}
void Focalized_xt20ReceiveBySoundPending(int menu_open, int shown)
{
    (void)menu_open;
    (void)shown;
}
int Focalized_xt20ReceiveBySoundActive(void) { return 0; }
void Focalized_xt20ReceiveBySoundScreen(void) {}
void Focalized_xt20ReceiveBySoundReset(void) {}
int Focalized_xt20ReceiveBySoundKey(const struct Focal_Event *event)
{
    (void)event;
    return 0;
}

#endif
