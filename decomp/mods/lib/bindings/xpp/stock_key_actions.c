/* SHUTTER and MOVIE REC: button actions that press stock's own keys. Each posts the key
 * events the camera's buttons produce, through lib/menu's one stock key injector
 * (xpp_stock_ui.h), so stock's REC key router, its readiness gates, AF and drive handle
 * them as a physical press: no capture or recording is started here. The engine
 * (button.c) delivers the bound button's PRESS, and its RELEASE, or CANCEL when the REC
 * context ends while it is held; the keys and the shooting state are the firmware's
 * (stock_keys.h).
 *
 * SHUTTER holds the shutter while the bound button is held: PRESS posts S1 then S2,
 * RELEASE and CANCEL release what was posted, S2 first. A full press that stock refuses
 * to queue releases the half press at once. Holding gives stock's burst in CH/CL; the
 * body's RELEASE/FOCUS PRIORITY decides when the picture is taken. Stock's router gates the
 * press by mode as for the physical button (in movie mode S2 starts and stops recording).
 * A press while the camera's shutter button is down stays the bound button's stock
 * function. */
#include "x70mod.h"
#include "fm_event.h"
#include "fujimod_binding_provider.h"
#include "xpp_stock_ui.h"
#include "stock_keys.h"

enum { SHUTTER_HALF = 1u, SHUTTER_FULL = 2u };
static unsigned int shutter_posted;     /* SHUTTER_HALF/FULL: presses posted, releases owed */
static unsigned int movie_rec_posted;
/* Debug: SHUTTER [0] presses begun, [1] full presses refused; MOVIE REC [2] presses posted. */
volatile unsigned int bindings_stock_key_action_counts[3];
X70_SHARED int bindings_stock_key_action_status[2];

static void shutter_release(void)
{
    xpp_stock_keys_consume(0);
    if (shutter_posted & SHUTTER_FULL) (void)xpp_stock_key_post(bindings_stock_keys.full_press, 1);
    if (shutter_posted & SHUTTER_HALF) (void)xpp_stock_key_post(bindings_stock_keys.half_press, 1);
    shutter_posted = 0;
}

static void shutter_press(void)
{
    if (shutter_posted || xpp_stock_key_post(bindings_stock_keys.half_press, 0)) return;
    shutter_posted = SHUTTER_HALF;
    xpp_stock_keys_consume(1u << bindings_stock_keys.half_press | 1u << bindings_stock_keys.full_press);
    ++bindings_stock_key_action_counts[0];
    if (!xpp_stock_key_post(bindings_stock_keys.full_press, 0)) {
        shutter_posted |= SHUTTER_FULL;
        return;
    }
    ++bindings_stock_key_action_counts[1];
    shutter_release();
}

/* Stock's key router gates the press by mode (a movie's S2 starts and stops recording). */
static int shutter_permitted(void) { return 1; }

static int shutter_claims(void)
{
    unsigned int shutter = 1u << bindings_stock_keys.half_press | 1u << bindings_stock_keys.full_press;
    return !shutter_posted && !(xpp_stock_physical_keys_down() & shutter);
}

/* A one-shot use (a dial step): a full press and its release at once. */
static void shutter_invoke(void)
{
    if (shutter_posted) return;         /* a bound button holds the shutter */
    shutter_press();
    shutter_release();
}

static void shutter_phase(enum x70_trigger_phase phase, unsigned int key)
{
    (void)key;
    if (phase == X70_TRIGGER_PRESS) shutter_press();
    else if (phase == X70_TRIGGER_RELEASE || phase == X70_TRIGGER_CANCEL) shutter_release();
}

static void movie_rec_release(void)
{
    if (movie_rec_posted) (void)xpp_stock_key_post(bindings_stock_keys.movie_rec, 1);
    movie_rec_posted = 0;
}

static void movie_rec_press(void)
{
    if (movie_rec_posted || xpp_stock_key_post(bindings_stock_keys.movie_rec, 0)) return;
    movie_rec_posted = 1;
    ++bindings_stock_key_action_counts[2];
}

/* Stock decides whether the press starts or stops a movie. */
static int movie_rec_permitted(void) { return 1; }

static void movie_rec_invoke(void)
{
    if (movie_rec_posted) return;
    movie_rec_press();
    movie_rec_release();
}

static void movie_rec_phase(enum x70_trigger_phase phase, unsigned int key)
{
    (void)key;
    if (phase == X70_TRIGGER_PRESS) movie_rec_press();
    else if (phase == X70_TRIGGER_RELEASE || phase == X70_TRIGGER_CANCEL) movie_rec_release();
}

static const char *shutter_label(const struct fujimod_action *action)
{
    (void)action;
    return "SHUTTER";
}

static const char *movie_rec_label(const struct fujimod_action *action)
{
    (void)action;
    return "MOVIE REC";
}

static const struct fujimod_action_ops shutter_operations = {.label = shutter_label};
static const struct fujimod_action shutter_action = {&shutter_operations, 0};
static const struct fujimod_action_ops movie_rec_operations = {.label = movie_rec_label};
static const struct fujimod_action movie_rec_action = {&movie_rec_operations, 0};

static const struct xpp_binding_provider shutter_provider = {
    FM_READ_LEGACY_BINDING(SHUTTER), &shutter_action,
    {.permitted = shutter_permitted, .invoke = shutter_invoke, .phase = shutter_phase,
     .claims = shutter_claims},
};
static const struct xpp_binding_provider movie_rec_provider = {
    FM_READ_LEGACY_BINDING(MOVIE_REC), &movie_rec_action,
    {.permitted = movie_rec_permitted, .invoke = movie_rec_invoke, .phase = movie_rec_phase},
};

static void register_actions(void)
{
    bindings_stock_key_action_status[0] = bindings_xpp_register_provider(&shutter_provider);
    bindings_stock_key_action_status[1] = bindings_xpp_register_provider(&movie_rec_provider);
}
FM_ON(FM_BootSettings, register_actions);
