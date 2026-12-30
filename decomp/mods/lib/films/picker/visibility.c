/* Hidden films in the EXR II pickers. lib/films holds the hidden set; the picker tables follow it, and
 * so does live processing while MONOCHROME is mapped to ACROS. */
#include "fm_event.h"
#include "film_sims.h"
#include "fm_films.h"
#include "fm_stock_settings.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "ui/record/ui_input_settings.h"

extern struct shared_ui_input_settings ui_input_settings;

X70_SHARED unsigned int film_visible_count = FILM_STOCK_CHOICES;

int film_hidden(unsigned int id) { return FM_Films_hidden(id); }

int film_installed(unsigned int id)
{
    unsigned int k;
    if (id >= FILM_USER_FIRST) return film_cards_enabled && film_user_find(id);
    if (id >= FILM_FIRST && !film_builtin_enabled) return 0;
    for (k = 0; k < FILM_STATIC_CHOICES; ++k)
        if (film_static_order[k] == id) return 1;
    return 0;
}

/* Every id a picker can list: stock and built-in films 0..31, then the SD card's. */
struct hidden_ids { unsigned int films, sd_card; };
static struct hidden_ids hidden_now(void)
{
    struct hidden_ids now = {0, 0};
    unsigned int i;
    for (i = 0; i < 32; ++i) now.films |= (unsigned int)FM_Films_hidden(i) << i;
    for (i = 0; i <= FILM_USER_LAST - FILM_USER_FIRST; ++i)
        now.sd_card |= (unsigned int)FM_Films_hidden(FILM_USER_FIRST + i) << i;
    return now;
}

/* The MONOCHROME films that develop as ACROS: provide.c's substitutes, of ids 7..10. */
#define MONOCHROME_FIRST 7u
#define MONOCHROME_COUNT 4u
static unsigned int monochrome_mappings(void)
{
    unsigned int i, mapped = 0;
    for (i = MONOCHROME_FIRST; i < MONOCHROME_FIRST + MONOCHROME_COUNT; ++i)
        mapped |= (unsigned int)(FM_Films_developed(i) != i) << i;
    return mapped;
}

/* Catalog arrival and settings load can happen after the first REC import. Rebuild mapped live
 * processing on the UI task without changing a profile. Stock can change the selection between
 * publications, and a selected ACROS and a hidden MONOCHROME have the same result, so compare the
 * mappings and not the films. */
X70_SHARED static int services_ready, refresh_posted;
X70_SHARED static unsigned int previous_mappings;
static void refresh_processing(void)
{
    unsigned int selected, mapped = monochrome_mappings(), changed = previous_mappings ^ mapped;
    /* Clear the flag first, so that a change from here on queues another turn. */
    refresh_posted = 0;
    previous_mappings = mapped;
    /* Movie exit restores stills with these mappings without republishing. */
    if (ui_input_settings.record_mode == 0x2c) return;
    selected = *(const volatile unsigned int *)FILM_NATIVE_VALUE_ADDRESS;
    if (selected - MONOCHROME_FIRST >= MONOCHROME_COUNT || !(changed & (1u << selected))) return;
    (void)FM_FilmEngine_refresh(selected);
    FM_StockSettingsRefreshProcessing();
}
static void refresh_later(void)
{
    if (!services_ready || refresh_posted || previous_mappings == monochrome_mappings()) return;
    refresh_posted = 1;
    if (x70_menu_post(refresh_processing) < 0) refresh_posted = 0;
}

static void films_changed(const struct FM_FilmsChanged *event)
{
    static X70_SHARED struct hidden_ids shown;
    const struct hidden_ids now = hidden_now();
    (void)event;
    if (now.films != shown.films || now.sd_card != shown.sd_card) {
        shown = now;
        film_user_rebuild();
    }
    refresh_later();
}
FM_ON(FM_FilmsChanged, films_changed);

static void start(void)
{
    services_ready = 1;
    refresh_later();
}
FM_ON(FM_BootScreenOn, start);
