/* HIDE FILMS: which film simulations the camera's pickers list (README.md). One settings owner for
 * the entire hidden set (not one owner per film). */
#include "fm_features.h"
#include "fm_film_lists.h"
#include "x70_settings.h"

FM_FEATURE("HIDE FILMS");

#if FM_FILM_LISTS_REGISTERED

#include <string.h>
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_films.h"
#include "fm_fujimod_page.h"
#include "fm_menu_declare.h"
#include "saved_ids.h"
#include "x70_menu.h"

/* ---- Saved set: "films" {"hidden":[ids]}. ---- */

static struct saved_ids saved;
static int decode(const char *text, int length)
{
    if (!HideFilms_decodeIds(text, length, &saved)) return -22;
    FM_Films_setHidden(saved.listed ? saved.films : 0);
    return 1;
}
static int encode(struct x70_json_writer *writer)
{
    saved.listed = FM_Films_hiddenSet(saved.films);
    return HideFilms_encodeIds(&saved, writer);
}
static char settings_buffer[512];
FM_NATIVE_SETTINGS_SECTION(film_visibility_settings, WHEN_READY, "films", decode, encode,
                           settings_buffer, sizeof settings_buffer, 0);

/* ---- Menu: a row for each film, or for a film with its filters. A row's item is its film's id
 * plus one: the page reserves zero. ---- */

static FM_FilmId film_of(uint32_t item) { return item ? item - 1u : 0u; }

static void copy_text(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    while (text[length] && length + 1 < sizeof out->utf8) {
        out->utf8[length] = text[length];
        ++length;
    }
    out->utf8[length] = 0;
    out->resource = 0;
}

unsigned int HideFilms_count(uint32_t parent)
{
    (void)parent;
    return FM_Films_count(FM_FILMS_ROWS);
}
uint32_t HideFilms_item(uint32_t parent, int index)
{
    FM_FilmId film;
    (void)parent;
    return index >= 0 && FM_Films_at(FM_FILMS_ROWS, (unsigned int)index, &film) ? film + 1u : 0;
}
void HideFilms_rowNode(uint32_t item, struct FM_MenuNode *out)
{
    static FM_ActionId action = FM_ACTION_NONE;
    const FM_FilmId id = film_of(item);
    FM_Film film;
    const int installed = FM_Films_describe(id, &film);
    out->kind = FM_MenuKind_VALUE;
    out->status = !installed ? FM_MenuStatus_HIDDEN : film.fixed ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
    if (action == FM_ACTION_NONE) action = FM_Action_find("hide_films_film");
    out->action = action;
    copy_text(&out->label, !installed ? "" : film.row[0] ? film.row : film.label);
    copy_text(&out->value, FM_Films_rowHidden(id) ? "HIDE" : "SHOW");
}

static int count(uint32_t item) { (void)item; return 2; }
static void option(uint32_t item, int index, struct FM_ActionOption *out)
{
    out->key = (uint32_t)index;
    out->allowed = !index || FM_Films_canHide(film_of(item));
    copy_text(&out->caption, index ? "HIDE" : "SHOW");
}
static int read(uint32_t item) { return FM_Films_rowHidden(film_of(item)); }
static enum FM_Result write(uint32_t item, int value)
{
    if (FM_Films_hide(film_of(item), value != 0) == FM_FILMS_REFUSED) return FM_Result_REJECTED;
    x70_menu_redraw();
    return FM_Result_DONE;
}

FM_ACTION(hide_films_film, .label = "FILM", .read = read, .write = write,
          .count = count, .option = option, .option_limit = 2,
          .settings = &film_visibility_settings);

/* LIMIT reserves the rows, two options each; the rows come from lib/films while the camera runs. */
FM_MENU(hide_films,
    PAGE("HIDE FILMS",
        ROWS(HideFilms_count, HideFilms_rowNode, HideFilms_item, LIMIT(FM_FILM_LISTS_ROWS, 2))));
#if defined(A7_CARD_TARGET)
FM_MENU_ATTACH(hide_films, IN(setup), ORDER(367));
#else
/* ORDER is the page's old key on the FUJIMOD page (0x1a3). */
FM_MENU_ATTACH(hide_films, IN(fujimod_page), ORDER(419));
#endif

static void features_changed(void) { FM_Films_suspendHiding(FM_FEATURE_HIDDEN()); }
FM_ON(FM_FeaturesChanged, features_changed);

#else

/* ---- The camera's pickers ask for the hidden stock films: "hide_films" {"hidden":[names]}. ---- */

#include "fm_stock_settings.h"
#include "saved_set.h"

static uint32_t hidden;
static char settings_buffer[384];

static int decode(const char *text, int length)
{
    uint32_t next;
    if (length < 0 || !FM_HideFilmsDecode(text, (size_t)length, &next))
        return -1;
    __atomic_store_n(&hidden, next, __ATOMIC_RELEASE);
    return 1;
}
static int encode(struct x70_json_writer *writer)
{
    return FM_HideFilmsEncode(__atomic_load_n(&hidden, __ATOMIC_ACQUIRE), writer);
}
static struct x70_settings_file settings =
    X70_SETTINGS_SECTION("hide_films", decode, encode, settings_buffer, sizeof settings_buffer, 0);

uint32_t FM_StockFilmHiddenKeys(void)
{
    /* The stock picker task can create the X-E5 settings card worker. */
    if (!settings.registered) {
        fm_features_start();
        (void)x70_settings_start(&settings, 300);
    }
    return FM_FEATURE_HIDDEN() ? 0 : __atomic_load_n(&hidden, __ATOMIC_ACQUIRE);
}

#endif
