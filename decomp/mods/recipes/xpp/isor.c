/* ISO RECIPE ("ISO-R") on the X-Processor Pro: the auto ISO a recipe supplies, kept apart from the owner's
 * AUTO1/AUTO2/AUTO3 (the X70's recipes/isor.c).
 *
 * A recipe with an AUTO ISO holds its values here instead of writing them into AUTO3: DEFAULT SENSITIVITY 200, MAX
 * SENSITIVITY (800/1600/3200/6400) and, when it names one, MIN SHUTTER SPEED. While that state is on and AUTO3 is the
 * selected ISO, lib/exposure supplies them to the camera (fm_exposure_auto_iso.h). No stock slot is written, so AUTO3
 * stays the owner's.
 *
 * Differences from the X70: selecting AUTO3 is left to the camera (the X100F's ISO dial at A and its AUTO choice:
 * stock's ISO apply 0x14c2170 depends on the dial's A state, the X100F port notes), so a recipe's ISO-R takes effect while AUTO3
 * is the selected AUTO ISO, as the AUTO3 fallback did; the state ends when the ISO choice is changed in a menu (lib/menu's
 * setp_apply_row report) or a C1-C7 slot is recalled; the ISO dial itself is not watched (off A the camera does not
 * ask for AUTO3, back on A ISO-R answers again). State survives power-off in SETTINGS.JSN ("iso_recipe", the X70's
 * {"max", "shutter"} form, shared with an X70 card).
 */
#include <string.h>
#include "x70mod.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_menu.h"
#include "fm_exposure_auto_iso.h"
#include "recipes_xpp.h"

#ifdef XPP_RECIPES_FULL
#ifndef XPP_RECIPES_FILES
int rec_setparam(void);
int rec_setparam_blocked(void);
extern volatile unsigned char menu_open;
#endif

/* Packed state, the X70's: maximum ISO << 16 | slowest-shutter denominator (0: none). 0 is off. */
X70_SHARED volatile unsigned int rx_isor_state;
static volatile unsigned int isor_saved;
static volatile int isor_refresh_posted;
static char isor_buffer[48];

static struct FM_AutoIsoLimits limits_of(unsigned int state)
{
    return (struct FM_AutoIsoLimits){.base = 200, .maximum = state >> 16, .slowest_shutter = state & 0xffffu};
}
static int offered(unsigned int state)
{
    const struct FM_AutoIsoLimits limits = limits_of(state);
    return FM_Exposure_offersAutoIso(&limits);
}
static void set_state(unsigned int state)
{
    const struct FM_AutoIsoLimits limits = limits_of(state);
    rx_isor_state = state;
    (void)FM_Exposure_supplyAutoIso(state ? &limits : 0);
}
int rx_isor_active(void) { return FM_Exposure_autoIsoSupplied(); }

/* ---- the recipes' side (ui task) ---- */
unsigned int rx_isor_get(void) { return rx_isor_state; }
/* A recipe's AUTO ISO as the state: its maximum (800/1600/3200/6400) and slowest shutter (c3, 0 none). */
unsigned int rx_isor_pack(const struct rx_recipe *r)
{
    int shutter = r->present & 1u << RX_AUTO3_SHUTTER && r->value[RX_AUTO3_SHUTTER] > 0 ?
        (200000 / r->value[RX_AUTO3_SHUTTER] + 1) / 2 : 0;
    const unsigned int maximum = (unsigned int)r->value[RX_AUTO3_MAX] << 16;
    if (!(r->present & 1u << RX_AUTO3_MAX) || !offered(maximum)) return 0;
    return offered(maximum | (unsigned int)shutter) ? maximum | (unsigned int)shutter : maximum;
}
/* The stock exposure inputs follow the state (FM_Exposure_refreshAutoIso), and live view
 * when no menu is up (with the menu up stock publishes as it closes). Never inside a shot (rx_shot_window): the
 * refresh waits, and menu.c's tick posts it once the window has ended. */
static volatile int isor_refresh_due;
static void refresh(void)
{
    if (rx_shot_window()) { isor_refresh_due = 1; return; }
    isor_refresh_due = 0;
    FM_Exposure_refreshAutoIso();
#ifndef XPP_RECIPES_FILES
    if (!READ(menu_open) && !rec_setparam_blocked()) (void)rec_setparam();
#endif
}
void rx_isor_put(unsigned int state)
{
    unsigned int before = rx_isor_state;
    set_state(state);
    if (state != isor_saved) {
        isor_saved = state;
        FM_NativeSettingsRequestSave(&rx_isor_settings, 0);
    }
    if (state != before) refresh();
}
/* A recipe applies: AUTO hands ISO-R its values, a fixed ISO ends it, no ISO leaves it as it is (the X70's apply). */
void rx_isor_apply(const struct rx_recipe *r)
{
    if (r->iso < 0) rx_isor_put(rx_isor_pack(r));
    else if (r->iso > 0) rx_isor_put(0);
}

/* ---- persistence: {"max": 800|1600|3200|6400, "shutter": denominator}; off is {} ---- */
static void refresh_on_ui(void) { isor_refresh_posted = 0; if (rx_isor_state || isor_refresh_due) refresh(); }
/* Timer task (menu.c's tick): a refresh held by a shot is posted to the ui task after it. Reads only when none is due. */
void rx_isor_tick(void)
{
    if (!isor_refresh_due || isor_refresh_posted || rx_shot_window()) return;
    isor_refresh_posted = 1;
    if (x70_menu_post(refresh_on_ui) < 0) isor_refresh_posted = 0;
}
static int isor_decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    int max = 0, shutter = 0, keys = 0, t;
    if (x70_json_parse(&json, text, length, tokens, 5) || tokens[0].type != JSMN_OBJECT) return -22;
    if ((t = x70_json_find(&json, 0, "max")) >= 0) {
        if (x70_json_integer(&json, t, &max) || (max != 800 && max != 1600 && max != 3200 && max != 6400)) return -22;
        ++keys;
    }
    if ((t = x70_json_find(&json, 0, "shutter")) >= 0) {
        if (x70_json_integer(&json, t, &shutter) || shutter <= 0 || shutter > 0xffff)
            return -22;
        ++keys;
    }
    const unsigned int state = (unsigned int)max << 16 | (unsigned int)shutter;
    if (keys != tokens[0].size || (shutter && (!max || !offered(state)))) return -22;
    isor_saved = state;
    set_state(state);
    /* The file arrives after stock computed its inputs: they follow on the ui task. */
    if (rx_isor_state && !isor_refresh_posted) { isor_refresh_posted = 1; if (x70_menu_post(refresh_on_ui) < 0) isor_refresh_posted = 0; }
    return 1;
}
static int isor_encode(struct x70_json_writer *w)
{
    unsigned int state = rx_isor_state;
    x70_json_text(w, "{");
    if (state) {
        x70_json_text(w, "\"max\":");
        x70_json_int(w, (int)(state >> 16));
        if (state & 0xffffu) {
            x70_json_text(w, ",\"shutter\":");
            x70_json_int(w, (int)(state & 0xffffu));
        }
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file rx_isor_settings =
    X70_SETTINGS_SECTION("iso_recipe", isor_decode, isor_encode, isor_buffer, sizeof isor_buffer, 0);
static void start(void) { (void)x70_settings_start(&rx_isor_settings, 300); }
X70_INIT_LATE(start);
#endif
