/* Optional native film providers (X70; the loaded-film table is film_user_table.c).
 * The generated choice list starts with the eleven stock choices; their records are filled at FM_BootSettings.
 * Registered providers publish built-in or loaded card choices and their records/resources together. The choice
 * list is written last, so a menu never sees a choice without its record. */
#include "api.h"
#include "fm_event.h"
#include "x70mod.h"
#include "film_sims.h"
#include "fm_film_loading.h"
#include "fm_films.h"
#include "x70_native_catalog.h"
#include "fm_event.h"
#if FILM_TARGET_X70
#include "film_icon_packs.h"
#endif
#include "x70_walkthrough_native.h"
#include <string.h>

X70_SHARED volatile unsigned int film_builtin_enabled, film_cards_enabled;
void film_offer_builtin(int offered) { film_builtin_enabled = offered != 0; film_user_publish(); }
void film_register_builtin(void) { film_builtin_enabled = 1; film_user_publish(); }
void film_register_cards(void) { film_cards_enabled = 1; film_user_publish(); }

NATIVE_CHOICE_RANGE(sd_card_films, film_children, FILM_FIRST + FILM_COUNT, FILM_USER_FIRST, FILM_USER_CAPACITY);

static void put_name(unsigned int resource, const char *text)
{
    unsigned short *entry = x70_native_supplementary_resources + (resource - X70_NATIVE_TEXT_FIRST) * X70_NATIVE_TEXT_WORDS;
    int i = 0;
    for (; text && text[i] && i < FILM_NAME_MAX; i++)
        entry[i] = (unsigned short)(0xe100 + (unsigned char)text[i]);
    for (; i < 28; i++)
        entry[i] = 0;
}

static unsigned int resource_of(unsigned int role, unsigned int slot)
{
    return FILM_USER_RESOURCE_FIRST + role * FILM_USER_CAPACITY + slot;
}

/* Static rows in picker order (film_static_order); built-in rows only while
 * built-ins are registered. Returns the number of static rows. */
static int static_shown(unsigned int k)
{
    unsigned int value = film_static_order[k];
    return film_builtin_enabled || value < FILM_FIRST || value >= FILM_FIRST + FILM_COUNT;
}
unsigned int film_static_rows(void)
{
    return FILM_STOCK_CHOICES + (film_builtin_enabled ? FILM_COUNT : 0);
}

#if FILM_TARGET_X70
/* Lettered artwork copies one of stock's icons, which are loaded only at FM_BootBackground. */
static int (*draw_letters)(unsigned int slot, const char *letters);
static void icons_loaded(void)
{
    draw_letters = film_icon_monogram_update;
    if (film_cards_enabled && film_users.count) film_user_rebuild();
}
FM_ON(FM_BootBackground, icons_loaded);
#endif

void film_user_rebuild(void)
{
    unsigned int count = film_cards_enabled ? film_users.count : 0, slot, menu, k, row;
    unsigned int order[FILM_CHOICE_CAPACITY], n = 0;
    if (count > FILM_USER_CAPACITY)
        count = FILM_USER_CAPACITY;
#if FILM_TARGET_X70
    for (slot = 0; draw_letters && slot < count; ++slot)
        draw_letters(slot, film_users.films[slot].icon_letters);
#endif
    /* Store static indices or card slots once; every surface uses this order.
     * Unpositioned cards retain their loader/ID order at the end. */
    for (slot = 0; slot <= FILM_STATIC_CHOICES; slot++) {
        for (k = 0; k < count; k++)
            if (!film_hidden(film_users.films[k].id) &&
                slot == (film_users.films[k].after_color ? FILM_AFTER_COLOR : FILM_STATIC_CHOICES))
                order[n++] = FILM_STATIC_CHOICES + k;
        if (slot < FILM_STATIC_CHOICES && static_shown(slot) && !film_hidden(film_static_order[slot]))
            order[n++] = slot;
    }
    /* A removed card may have contained the sole shown film. Keep PROVIA
     * reachable until it returns, without erasing the stored hidden set. */
    if (!n) order[n++] = 0;
    /* Hide the list until both choices and their records are rebuilt. */
    film_children[0] = FILM_CHOICE_END;
    film_children[1] = 0;
    for (slot = 0; slot < FILM_USER_CAPACITY; slot++)
        for (k = 0; k < FILM_ROLE_COUNT; k++)
            if (k != FILM_DESCRIPTION_ROLE)
                put_name(resource_of(k, slot), slot < count ? film_users.films[slot].name : 0);
    for (menu = 0; menu < FILM_MENU_COUNT; menu++) {
        unsigned int *rows = film_record_tables[menu];
        const unsigned int *template = film_user_templates[menu];
        /* Terminate the record list before rewriting its rows. */
        for (k = 0; k < FILM_RECORD_WORDS; k++)
            rows[FILM_RECORD_WORDS * n + k] = ~0u;
        for (row = 0; row < n; row++) {
            unsigned int *row_words = rows + FILM_RECORD_WORDS * row;
            const struct film_user *film;
            slot = order[row];
            if (slot < FILM_STATIC_CHOICES) {
                for (k = 0; k < FILM_RECORD_WORDS; k++)
                    row_words[k] = film_static_records[menu][slot][k];
                continue;
            }
            slot -= FILM_STATIC_CHOICES;
            film = &film_users.films[slot];
            for (k = 0; k < FILM_RECORD_WORDS; k++) {
                unsigned int v = template[k];
                if ((v & ~0xfu) == FILM_ROLE_MARK)
                    v = resource_of(v & 0xf, slot);
                else if (v == FILM_ICON_PICKER_MARK)
#if FILM_TARGET_X70
                    v = film_icon_monogram_id(slot, 0) ? film_icon_monogram_id(slot, 0) : film->icon_picker;
#else
                    v = film->icon_picker;
#endif
                else if (v == FILM_ICON_Q_MARK)
#if FILM_TARGET_X70
                    v = film_icon_monogram_id(slot, 1) ? film_icon_monogram_id(slot, 1) : film->icon_q;
#else
                    v = film->icon_q;
#endif
                row_words[k] = v;
            }
        }
    }
    film_children[2 * n] = FILM_CHOICE_END;
    film_children[2 * n + 1] = 0;
    /* Publish the first key last, after the complete record and choice tables. */
    for (row = n; row > 0; row--) {
        slot = order[row - 1];
        film_children[2 * (row - 1) + 1] = 0;
        film_children[2 * (row - 1)] = slot < FILM_STATIC_CHOICES ? film_static_order[slot] :
            FILM_USER_KEY(film_users.films[slot - FILM_STATIC_CHOICES].id);
    }
    film_visible_count = n;
    film_users.generation += 1;
}
/* The records are zero-filled storage (generate.py). Until a provider
 * publishes, the pickers list the stock films in film_children's initialized
 * rows; give those rows their records. Stock reads the tables only from
 * menus, after FM_BootSettings, which runs before
 * dispatch_initialize_interfaces and so before any task starts. A provider
 * that published first (film_users.generation) already wrote them. */
static void film_records_init(void)
{
    unsigned int menu, row, slot, k;
    if (film_users.generation)
        return;
    for (menu = 0; menu < FILM_MENU_COUNT; menu++) {
        unsigned int *rows = film_record_tables[menu];
        for (row = 0; film_children[2 * row] != FILM_CHOICE_END; row++) {
            for (slot = 0; film_static_order[slot] != film_children[2 * row]; slot++)
                ;
            for (k = 0; k < FILM_RECORD_WORDS; k++)
                rows[FILM_RECORD_WORDS * row + k] = film_static_records[menu][slot][k];
        }
        for (k = 0; k < FILM_RECORD_WORDS; k++)
            rows[FILM_RECORD_WORDS * row + k] = ~0u;
    }
}
FM_ON(FM_BootSettings, film_records_init);

void film_user_publish(void)
{
    film_user_rebuild();
    FM_Films_publish();
}

/* The choices are rebuilt here, on the loader's task. Processing must not read
 * a half-written recipe: it uses PROVIA while the films load. */
int FM_FilmPicker_publishing(void) { return 0; }
void FM_FilmPicker_releaseFilms(void) { film_user_publish(); }
int FM_FilmPicker_watching(void) { return 0; }
void FM_FilmPicker_sdCardChanged(void) {}

/* Description lines of a card film's description resource (see thunks). */
const struct film_user *film_user_by_description(unsigned int resource)
{
    unsigned int slot = resource - FILM_USER_DESCRIPTION_FIRST;
    return slot < film_users.count && slot < FILM_USER_CAPACITY ? &film_users.films[slot] : 0;
}

/* Recipes can refer to a loaded SD card file before picker publication. */
unsigned int FM_FilmIdentity_loadedCount(void)
{
    unsigned int count = film_users.count;
    return count < FILM_USER_CAPACITY ? count : FILM_USER_CAPACITY;
}
