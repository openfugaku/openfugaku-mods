/* FUJIMOD > FILM ICONS: STOCK / TILES / FRAMES (lib/films/icon-packs), X100F 2.12.
 * The X70 row (../x70-110/film_icons.c): one choice row, key 7 on the FUJIMOD page, and
 * one SETTINGS.JSN section ("film_icons": {"pack"}). The pack applies at once: every film
 * icon's next draw uses it.
 *
 * Differences from the X70, both from this body's menu engine (lib/menu/xpp):
 * - the option popup draws text rows only, so the options show their names without the
 *   X70's PROVIA sample icons (no sample buffers are kept);
 * - the settings document is read on the settings timer, so a saved pack is built on the
 *   `ui` task (x70_menu_post) after the section is applied, never in the timer. A choice in
 *   the menu runs on the `ui` task already. The STOCK artwork of Neutral and LEICA X is cut
 *   there too, once.
 */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_lifetime.h"
#include "film_icon_packs.h"
#include "../../../settings/generated/film_icons.generated.h"

extern const struct xpp_menu_item fujimod_page_item;

/* Requested pack: the row's value and the saved one. The drawn pack is
 * film_icon_pack_current(); they differ only while a pack is refused. */
X70_SHARED volatile int film_icon_pack_setting;
static char film_icons_settings_buffer[64];
static struct x70_timer retry_timer, release_timer;
static unsigned int quiet_ticks;
extern volatile unsigned char menu_open[];   /* stock: nonzero while a menu or the Q menu is up */

/* ui task: free the packs that are not drawn (STOCK: all of them). */
static void release_on_ui(void)
{
    film_icon_pack_release();
}

/* Timer thread, once a second while an undrawn pack holds memory: two quiet seconds with no
 * menu open, so no drawn object still names its blobs, then the free on the ui task. No
 * timer otherwise. */
static void release_tick(void)
{
    if (!film_icon_pack_spare_bytes()) { (void)x70_timer_stop(&release_timer); return; }
    quiet_ticks = menu_open[0] ? 0 : quiet_ticks + 1;
    if (quiet_ticks >= 2 && !x70_menu_post(release_on_ui)) quiet_ticks = 0;
}

/* ui task: STOCK art once, then the requested pack (built on first use). */
static void apply(int value)
{
    film_icon_stock_art();
    if (film_icon_pack_select((unsigned int)value) < 0)
        film_icon_pack_setting = (int)film_icon_pack_current();
    if (film_icon_pack_spare_bytes() && !release_timer.running) {
        quiet_ticks = 0;
        (void)x70_timer_start(&release_timer, X70_TIMER_PERIODIC, 1000, release_tick);
    }
}

static void apply_on_ui(void) { apply(film_icon_pack_setting); }

static void post_apply(void)
{
    /* The ui queue is full: try again in a second (one-shot, no ticks otherwise). */
    if (x70_menu_post(apply_on_ui))
        (void)x70_timer_start(&retry_timer, X70_TIMER_ONESHOT, 1000, post_apply);
}

int film_icons_decode(const char *text, int length)
{
    settings_film_icons_t candidate;
    if (json_parse_settings_film_icons_with_len(text, length, &candidate)) return -22;
    /* The generated enum starts with UNSET; STOCK is its first name. */
    film_icon_pack_setting = candidate.pack ? (int)candidate.pack - 1 : 0;
    return 1;
}

int film_icons_encode(struct x70_json_writer *writer)
{
    settings_film_icons_t candidate;
    json_defaults_settings_film_icons(&candidate);
    candidate.pack = (settings_film_icons_pack_t)(film_icon_pack_setting + 1);
    return json_emit_settings_film_icons(&candidate, 0, writer);
}

/* Settings timer, after the section (or its absence, "{}") was decoded. */
static void applied(int used)
{
    (void)used;
    post_apply();
}

X70_SHARED struct x70_settings_file film_icons_settings =
    X70_SETTINGS_SECTION("film_icons", film_icons_decode, film_icons_encode,
                         film_icons_settings_buffer, sizeof film_icons_settings_buffer, applied);

/* Names are the saved values; enum order matches the schema and the packs. */
static const struct x70_setting_choice choices[] = {
    {"stock", FILM_ICON_PACK_STOCK}, {"tiles", 1}, {"frames", 2}, {0, 0}};
static const char *const labels[] = {"STOCK", "TILES", "FRAMES"};
typedef char film_icons_choice_count[sizeof labels / sizeof *labels == FILM_ICON_PACKS + 1 ? 1 : -1];

X70_MENU_ITEM(film_icons_item, VALUE) = {
    .parent_item = &fujimod_page_item, .key = 7, .label = "FILM ICONS",
    .file = &film_icons_settings, .value = &film_icon_pack_setting,
    .choices = choices, .choice_labels = labels, .changed = apply,
};

static void film_icons_boot(void)
{
    x70_settings_start(&film_icons_settings, 300);
}
X70_INIT_LATE(film_icons_boot);
