/* lib/films: card films (FUJIMOD\FILMS, README.md "Card films"), shared by the bodies that
 * select films through a stock choice.
 *
 * films/files parses the files into film_users (film_sims.h) at idle
 * REC and calls film_user_publish, defined here: each loaded film becomes a recipe the body's
 * processing applies (film_card_recipes) and the text of one card row of the FILM SIMULATION
 * stock choice (choice.c: keys after the added films, slot order). The rows past the loaded
 * films are hidden through lib/menu-stock-choices' xpp_menu_stock_show, on the `ui` task.
 *
 * The body's film_body.h names its property and recipe type; its film_cards_body_<body>.h converts a
 * loaded film into a recipe (what the stock processing keeps, and the refit of other curve
 * segment widths). Per-film gain tables (`table`) have no counterpart on these bodies and are
 * ignored.
 *
 * Nothing here writes stored state: the files are read by the loader, the selection is the
 * stock choice's (FUJIMOD/SETTINGS.JSN). */
#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif
#include <string.h>
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_stock.h"
#include "film_sims.h"
#include "fm_film_loading.h"
#include "fm_film_xpp_choices.h"
#include "fm_films.h"
#ifdef XPP_FILM_CARD_SNAPSHOTS
#include "fm_film_xpp.h"
#endif
#include "x70_lifetime.h"
#include "xpp_stock_entry.h"

/* A loaded film with everything the body's stage takes from it. */
void FM_FilmCard_convertFilm(const struct film_user *film, film_body_recipe *out);

#define DETAIL_SIZE (3 * (FILM_LINE_MAX + 1) + 1)

typedef char card_capacity[FILM_USER_CAPACITY == FILM_BODY_CARDS ? 1 : -1];
/* Processing reads slots [0, film_card_count). Without XPP_FILM_CARD_SNAPSHOTS the
 * publisher clears the count before it rewrites a recipe; with it, the published
 * array, ids and count change only under catalog_lock in publish_on_ui, while the
 * loader fills the staged catalog. */
X70_SHARED film_body_recipe film_card_recipes[FILM_BODY_CARDS];
X70_SHARED unsigned char film_card_ids[FILM_BODY_CARDS];
X70_SHARED volatile unsigned int film_card_count;
/* Card rows shown in the lists (lib/menu-stock-choices), and the count asked for. */
X70_SHARED volatile unsigned int film_card_shown, film_card_wanted;
/* Diagnostics, read by the tests: publishes, refitted curves, refused shows. */
X70_SHARED volatile unsigned int film_card_publishes, film_card_refits, film_card_show_refusals;

static char names[FILM_BODY_CARDS][FILM_NAME_MAX + 1];
static char details[FILM_BODY_CARDS][DETAIL_SIZE];
static char files[FILM_BODY_CARDS][FILM_FILE_NAME_MAX];
static volatile unsigned int media_epoch;
extern unsigned int FM_Cardio_mediaEpochSeen(void) __attribute__((weak));

#ifdef XPP_FILM_CARD_SNAPSHOTS
extern volatile unsigned char ui_mode, menu_open, ui_capture_state, ui_capture_block, raw_backup_flag;

enum { CATALOG_EMPTY, CATALOG_FILLING, CATALOG_READY };
static X70_SHARED unsigned int catalog_stage, catalog_lock;
/* Zero-initialized writable staging in the data region (X70_DATA_REGION_ZERO), cached:
 * the loader fills it and the UI task's swap reads it after catalog_stage's release/acquire.
 * The X-Processor Pro's two Cortex-A7 cores keep their L1 caches coherent through the SCU
 * (lib/caches/README.md), so cached storage needs no maintenance here. X70_SHARED does not
 * fit: on the X-T20 the shared sections of located-0 objects link into the
 * located-1-executable extent, which has about 2 KiB left on the 47-mod card. */
static struct {
    film_body_recipe recipes[FILM_BODY_CARDS];
    unsigned char ids[FILM_BODY_CARDS];
    char names[FILM_BODY_CARDS][FILM_NAME_MAX + 1];
    char details[FILM_BODY_CARDS][DETAIL_SIZE];
    char files[FILM_BODY_CARDS][FILM_FILE_NAME_MAX];
    unsigned int count, epoch;
} staged X70_DATA_REGION_ZERO(film_card_staged);
X70_SHARED volatile unsigned int film_card_generation;
/* A page that covers every film list set it: a catalog is published although the menu is open, in PLAY too. */
volatile unsigned char FM_FilmCards_publishNow;

int FM_FilmPicker_publishing(void)
{
    return __atomic_load_n(&catalog_stage, __ATOMIC_ACQUIRE) != CATALOG_EMPTY;
}
#endif

/* Movie selection follows enabled, loaded files, independent of the
 * picker snapshot which may still be waiting for the menu to close. */
unsigned int FM_FilmIdentity_loadedCount(void)
{
    unsigned int count = film_cards_enabled ? film_users.count : 0;
    return count < FILM_BODY_CARDS ? count : FILM_BODY_CARDS;
}

unsigned int FM_filmCardCount(void)
{
    return FM_Cardio_mediaEpochSeen && media_epoch != FM_Cardio_mediaEpochSeen() ? 0 : film_card_count;
}

int FM_filmCardSlot(unsigned int id)
{
    unsigned int slot, count = FM_filmCardCount();
    for (slot = 0; slot < count; ++slot)
        if (film_card_ids[slot] == id) return (int)slot;
    return -1;
}

#ifdef XPP_FILM_CARD_SNAPSHOTS
/* Called from synchronous profile builders, including interrupt context.
 * A busy catalog returns immediately so the live service can retry. */
int FM_filmCardSnapshot(unsigned int id, film_body_recipe *recipe)
{
    int slot;
    if (__atomic_exchange_n(&catalog_lock, 1, __ATOMIC_ACQUIRE)) return -1;
    slot = FM_filmCardSlot(id);
    if (slot >= 0) *recipe = film_card_recipes[slot];
    __atomic_store_n(&catalog_lock, 0, __ATOMIC_RELEASE);
    return slot >= 0;
}
#endif

const char *FM_filmCardFile(unsigned int id)
{
    int slot = FM_filmCardSlot(id);
    return slot < 0 ? 0 : files[slot];
}

const char *FM_filmCardName(unsigned int id)
{
    int slot = FM_filmCardSlot(id);
    return slot < 0 ? 0 : names[slot];
}

#define CARD_TEXT(i) { XPP_MENU_TEXT_MAGIC, names[i] }
#define CARD_DETAIL(i) { XPP_MENU_TEXT_MAGIC, details[i] }
/* The card rows' label texts (film_labels.generated.c points at them): the record words
 * name these structs and the menu reads ->text when it draws, so a publish needs no row
 * rewrite. */
__attribute__((used, aligned(4))) struct xpp_menu_text film_card_names[FILM_BODY_CARDS] = {
    CARD_TEXT(0), CARD_TEXT(1), CARD_TEXT(2), CARD_TEXT(3), CARD_TEXT(4),
    CARD_TEXT(5), CARD_TEXT(6), CARD_TEXT(7), CARD_TEXT(8), CARD_TEXT(9) };
__attribute__((used, aligned(4))) struct xpp_menu_text film_card_details[FILM_BODY_CARDS] = {
    CARD_DETAIL(0), CARD_DETAIL(1), CARD_DETAIL(2), CARD_DETAIL(3), CARD_DETAIL(4),
    CARD_DETAIL(5), CARD_DETAIL(6), CARD_DETAIL(7), CARD_DETAIL(8), CARD_DETAIL(9) };

#include <target/fm_film_cards_body.h>

/* A body whose conversion needs more of the loaded film than its recipe (its base, the groups
 * its file gives) defines FILM_BODY_CONVERT_FILM(film, out). */
#ifndef FILM_BODY_CONVERT_FILM
void FM_FilmCard_convert(const struct film_recipe *in, film_body_recipe *out)
{
    convert(in, out);
}
#define FILM_BODY_CONVERT_FILM(film, out) FM_FilmCard_convert(&(film)->recipe, out)
#endif

#ifndef XPP_FILM_CARD_SNAPSHOTS
static void barrier(void)
{
    __asm__ volatile ("dmb" ::: "memory");
}
/* 0 on a body that builds live view again by itself. */
static void (*const rebuild_live)(unsigned int key) = FILM_BODY_REFRESH;
#endif

static void copy_text(char *out, unsigned int size, const char *text)
{
    unsigned int i = 0;
    for (; text[i] && i + 1 < size; ++i) {
        unsigned char c = (unsigned char)text[i];
        out[i] = c >= 32 && c < 127 ? (char)c : '?';
    }
    out[i] = 0;
}

/* The description preview lines (0xe100-encoded ASCII, lib/film-storage) as one text. */
static void copy_lines(char *out, const struct film_user *film)
{
    unsigned int n = 0, line, i;
    for (line = 0; line < film->line_count && line < 3; ++line) {
        if (line) out[n++] = '\n';
        for (i = 0; i < FILM_LINE_MAX && film->lines[line][i]; ++i)
            out[n++] = (char)(film->lines[line][i] & 0xff);
    }
    out[n] = 0;
}

static unsigned int show_posted;

/* A refused row update is retried on a one-shot timer, re-armed only until the
 * UI task has shown the rows the publisher asked for. */
#define TICK_MS 300
void film_cards_tick(void);
static struct x70_timer film_cards_timer;
static unsigned int film_cards_armed;
static void film_cards_fired(void)
{
    __atomic_store_n(&film_cards_armed, 0, __ATOMIC_RELEASE);
    film_cards_tick();
}
XPP_STOCK_CALLBACK(film_cards_fired);
static void film_cards_retry(void)
{
    if (__atomic_exchange_n(&film_cards_armed, 1, __ATOMIC_ACQUIRE)) return;
    if (x70_timer_start(&film_cards_timer, X70_TIMER_ONESHOT, TICK_MS, film_cards_fired))
        __atomic_store_n(&film_cards_armed, 0, __ATOMIC_RELEASE);
}

#ifdef XPP_FILM_CARD_SNAPSHOTS
static int invalidated(void)
{
    return film_card_count && FM_Cardio_mediaEpochSeen &&
        media_epoch != FM_Cardio_mediaEpochSeen();
}

/* Only the UI task changes the published catalog and native row mapping.
 * Defer while a picker can still confirm a key from the current list. */
static int publish_on_ui(void)
{
    unsigned int ready = __atomic_load_n(&catalog_stage, __ATOMIC_ACQUIRE) == CATALOG_READY;
    unsigned int removed = invalidated();
    unsigned int capture = ui_capture_state;
    unsigned int epoch;

    if (!ready && !removed) return 1;
    if (((ui_mode != 3 || menu_open) && !(FM_FilmCards_publishNow && (ui_mode == 3 || ui_mode == 4))) || (capture != 0 && capture != 2) || ui_capture_block || raw_backup_flag)
        return 0;
    if (__atomic_exchange_n(&catalog_lock, 1, __ATOMIC_ACQUIRE)) return 0;
    epoch = FM_Cardio_mediaEpochSeen ? FM_Cardio_mediaEpochSeen() : 0;
    if (ready && staged.epoch == epoch) {
        memcpy(film_card_recipes, staged.recipes, sizeof film_card_recipes);
        memcpy(film_card_ids, staged.ids, sizeof film_card_ids);
        memcpy(names, staged.names, sizeof names);
        memcpy(details, staged.details, sizeof details);
        memcpy(files, staged.files, sizeof files);
        film_card_count = staged.count;
    } else {
        film_card_count = 0;
    }
    media_epoch = epoch;
    film_card_wanted = film_card_count;
    ++film_card_generation;
    ++film_card_publishes;
    __atomic_store_n(&catalog_lock, 0, __ATOMIC_RELEASE);
    if (ready) __atomic_store_n(&catalog_stage, CATALOG_EMPTY, __ATOMIC_RELEASE);
    FM_filmCardCatalogChanged();
    FM_Films_publish();
    FM_FilmXpp_rebuildLive();
    return 1;
}
#endif

static int needs_show(void)
{
#ifdef XPP_FILM_CARD_SNAPSHOTS
    if (__atomic_load_n(&catalog_stage, __ATOMIC_ACQUIRE) == CATALOG_READY || invalidated())
        return 1;
#endif
    return film_card_shown != film_card_wanted;
}

/* On the `ui` task: show the card rows the publisher asked for. Hiding is refused outside
 * REC; film_cards_tick posts again until it is accepted. */
static void show_now(void)
{
    unsigned int wanted;
    __atomic_store_n(&show_posted, 0, __ATOMIC_RELEASE);
#ifdef XPP_FILM_CARD_SNAPSHOTS
    if (!publish_on_ui()) {
        film_cards_retry();
        return;
    }
#endif
    wanted = film_card_wanted;
    if (FM_filmShowChoices(FILM_BODY_COUNT + wanted) == 0)
        film_card_shown = wanted;
    else
        ++film_card_show_refusals;
    if (needs_show()) film_cards_retry();
}

static void request_show(void)
{
    if (!needs_show() || __atomic_exchange_n(&show_posted, 1, __ATOMIC_ACQUIRE)) return;
    if (x70_menu_post(show_now) != 0)
        __atomic_store_n(&show_posted, 0, __ATOMIC_RELEASE);
}

/* Retry a row update the UI task refused. */
void film_cards_tick(void)
{
    request_show();
    if (needs_show() || __atomic_load_n(&show_posted, __ATOMIC_ACQUIRE))
        film_cards_retry();
}

#ifdef XPP_FILM_CARD_SNAPSHOTS
void FM_FilmPicker_sdCardChanged(void)
{
    film_cards_tick();
    FM_FilmXpp_rebuildLive();
}
/* The published catalog is its own copy and stays until the next one. */
void FM_FilmPicker_releaseFilms(void) {}
/* The rows of a removed SD card go away. Its removal shows only in stock's drive context. */
int FM_FilmPicker_watching(void) { return 1; }
#else
/* Processing reads the published recipes in place: it uses PROVIA while the films load. */
int FM_FilmPicker_publishing(void) { return 0; }
void FM_FilmPicker_releaseFilms(void) { film_user_publish(); }
int FM_FilmPicker_watching(void) { return 0; }
void FM_FilmPicker_sdCardChanged(void) {}
#endif

void FM_FilmCard_convertFilm(const struct film_user *film, film_body_recipe *out)
{
    FILM_BODY_CONVERT_FILM(film, out);
#ifdef FM_FILM_RGB_CURVES
    if (film->rgb) {
        out->channels = 1;
        memcpy(out->points2, film->points_g, sizeof out->points2);
        memcpy(out->points3, film->points_b, sizeof out->points3);
    }
#endif
}

void film_user_publish(void)
{
    unsigned int count = film_cards_enabled ? film_users.count : 0, slot;
    unsigned int epoch = FM_Cardio_mediaEpochSeen ? FM_Cardio_mediaEpochSeen() : 0;
    if (count > FILM_BODY_CARDS) count = FILM_BODY_CARDS;
#ifdef XPP_FILM_CARD_SNAPSHOTS
    /* The loader waits for the previous UI handoff before changing film_users. */
    __atomic_store_n(&catalog_stage, CATALOG_FILLING, __ATOMIC_RELEASE);
    for (slot = 0; slot < count; ++slot) {
        const struct film_user *film = &film_users.films[slot];
        FM_FilmCard_convertFilm(film, &staged.recipes[slot]);
        staged.ids[slot] = (unsigned char)film->id;
        strcpy(staged.files[slot], film->file);
        copy_text(staged.names[slot], sizeof staged.names[slot], film->name);
        copy_lines(staged.details[slot], film);
    }
    staged.count = count;
    staged.epoch = epoch;
    __atomic_store_n(&catalog_stage, CATALOG_READY, __ATOMIC_RELEASE);
    film_cards_tick();
#else
    film_card_count = 0;                /* processing leaves the old recipes first */
    barrier();
    for (slot = 0; slot < count; ++slot) {
        const struct film_user *film = &film_users.films[slot];
        FM_FilmCard_convertFilm(film, &film_card_recipes[slot]);
        film_card_ids[slot] = (unsigned char)film->id;
        strcpy(files[slot], film->file);
        copy_text(names[slot], sizeof names[slot], film->name);
        copy_lines(details[slot], film);
    }
    for (; slot < FILM_BODY_CARDS; ++slot)
        names[slot][0] = details[slot][0] = 0;
    media_epoch = epoch;
    barrier();
    film_card_count = count;
    film_card_wanted = count;
    ++film_card_publishes;
    FM_Films_publish();
    /* A chosen film that was loading developed as PROVIA until now. */
    if (rebuild_live) rebuild_live(0);
    request_show();
    if (film_card_shown != film_card_wanted || __atomic_load_n(&show_posted, __ATOMIC_ACQUIRE))
        film_cards_retry();
#endif
}
