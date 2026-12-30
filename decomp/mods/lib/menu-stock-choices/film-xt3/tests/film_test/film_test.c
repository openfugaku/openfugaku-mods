/* Test mod for lib/menu-stock-choices' FILM SIMULATION binding (../../film.generated.c): two
 * extra film keys 0x20 and 0x21 standing on PROVIA (key 0), with a name, a description and
 * stock icon IDs in every icon role (row icon, Q tile, list-column badge), so a graph test
 * can tell each role's word from the like row's. No processing side. current() shows an
 * extra key only while the stock value underneath is PROVIA. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"

#define FILM 0x2fcu         /* UI_SETP_FILM_SIM */
#define PROVIA 0u
#define FIRST 0x20u
#define COUNT 2u

X70_SHARED volatile unsigned int film_test_enabled, film_test_value;
X70_SHARED volatile int film_test_status = -2;      /* enrollment result; -2 before FM_BootSettings */
/* Calls of apply, clear and current. */
X70_SHARED volatile unsigned int film_test_calls[3];

static int extra(unsigned int key) { return key >= FIRST && key < FIRST + COUNT; }

static unsigned int current(void *unused)
{
    (void)unused;
    ++film_test_calls[2];
    if (!film_test_enabled || !extra(film_test_value) || x70_settings_current_stock(FILM) != PROVIA)
        return X70_MOD_VALUE_NONE;
    return film_test_value;
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    ++film_test_calls[0];
    if (!extra(key)) return;
    x70_settings_apply_stock(FILM, PROVIA);
    film_test_enabled = 1;
    film_test_value = key;
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    ++film_test_calls[1];
    film_test_enabled = 0;
    film_test_value = key;
}

XPP_MENU_TEXT(film_test_one_text, "FILM TEST ONE");
XPP_MENU_TEXT(film_test_one_detail, "First extra film\non PROVIA");
XPP_MENU_TEXT(film_test_two_text, "FILM TEST TWO");
static const unsigned int likes[] = { PROVIA, PROVIA };
/* Velvia's and ASTIA's stock icons stand in for the films' own (icon, tile, badge). */
static const struct xpp_menu_stock_label labels[] = {
    { &film_test_one_text, &film_test_one_detail, 0xff00043bu, 0xff000496u, 0xff000570u },
    { &film_test_two_text, 0, 0xff00043cu, 0xff000497u, 0xff000571u },
};
XPP_MENU_STOCK_ROWS(film_test_rows, film_simulation, FIRST, likes, labels);

static const char *const film_names[] = { "film_test_one", "film_test_two" };
X70_STOCK_CHOICE(film_test_choice, FILM, FIRST, "film_simulation", film_names,
    .current = current, .apply = apply, .clear = clear);

static void init(void)
{
    film_test_status = film_test_choice_register();
}
FM_ON(FM_BootSettings, init);
