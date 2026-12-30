/* The SD card's films as this camera's film records (film_users): what the
 * loader (films/files) does with each document, and the built-in films. */
#include <string.h>
#include "film_sims.h"
#include "fm_film_built_ins.h"
#include "fm_film_document.h"
#include "fm_film_loading.h"
#include "fm_film_records.h"

/* The loader is between begin and finish: film_users is not a catalog. */
static bool filling;
static struct film_user held, refreshed;

unsigned int FM_FilmRecords_capacity(void) { return FILM_USER_CAPACITY; }

enum FM_FilmRecordKind FM_FilmRecords_kind(unsigned int id)
{
    const struct film_user *film = film_user_find(id);
    return !film ? FM_FILM_RECORD_NONE : film->builtin ? FM_FILM_RECORD_BUILT_IN : FM_FILM_RECORD_FILE;
}

/* ---- built-in films ---- */

struct FM_FilmBuiltIns FM_filmBuiltIns;

static int is_built_in(unsigned int id)
{
    unsigned int i;
    for (i = 0; i < FM_filmBuiltIns.count; i++)
        if (FM_filmBuiltIns.films[i].id == id)
            return 1;
    return 0;
}

/* The film-defining fields a file sets: recipe, name and position. The
 * file name, author, description text and artwork are not compared, so old
 * shipped copies stay identical when a built-in's caption is reworded or it
 * gets its own icon (LEICA X: classic-chrome on SD cards up to 20261106, leica-x
 * built in, for FILM ICONS). */
static int same_film(const struct film_user *a, const struct film_user *b)
{
    return !memcmp(&a->recipe, &b->recipe, sizeof a->recipe) &&
        !strcmp(a->name, b->name) && a->after_color == b->after_color;
}

unsigned int FM_FilmRecords_mergeBuiltIns(unsigned int count)
{
    unsigned int b, k;
    for (b = 0; b < FM_filmBuiltIns.count; b++) {
        const struct film_user *builtin = &FM_filmBuiltIns.films[b];
        for (k = 0; k < count && film_users.films[k].id != builtin->id; k++)
            ;
        if (k < count) {
            /* An identical file is the built-in: it keeps the built-in's
             * file name, so recipes naming it still resolve. */
            if (same_film(&film_users.films[k], builtin)) {
                film_users.films[k] = *builtin;
                film_users.films[k].builtin = FILM_BUILTIN_CARD_IGNORED;
            }
        } else if (count < FILM_USER_CAPACITY) {
            film_users.films[count++] = *builtin;
        }
    }
    for (b = 1; b < count; b++)                         /* insertion sort by ID */
        for (k = b; k > 0 && film_users.films[k].id < film_users.films[k - 1].id; k--) {
            static struct film_user t;
            t = film_users.films[k];
            film_users.films[k] = film_users.films[k - 1];
            film_users.films[k - 1] = t;
        }
    return count;
}

/* 1 while the published films are built-ins only (none loaded from an SD card). */
static int only_builtins(void)
{
    unsigned int i;
    for (i = 0; i < film_users.count; i++)
        if (film_users.films[i].builtin != 1) return 0;
    return 1;
}

void FM_FilmRecords_addBuiltIns(const struct FM_FilmBuiltInText *texts, unsigned int count)
{
    unsigned int i;
    for (i = 0; i < count && FM_filmBuiltIns.count < FM_FILM_BUILT_INS; i++) {
        struct film_user *film = &FM_filmBuiltIns.films[FM_filmBuiltIns.count];
        int id = FM_FilmDocument_id(texts[i].file);
        memset(film, 0, sizeof *film);
        if (id < 0 || is_built_in((unsigned int)id))
            continue;
        film->id = (unsigned int)id;
        strcpy(film->file, texts[i].file);
        if (FM_FilmDocument_parse(film, (const char *)texts[i].text, (int)texts[i].length) != 0) {
            film->id = 0;
            continue;
        }
        film->builtin = 1;
        FM_filmBuiltIns.count += 1;
    }
    /* No SD card read yet: publish the built-ins alone, again for each owner that
     * registers more. A listing in progress merges them when it finishes. */
    if (!filling && only_builtins()) {
        film_users.count = FM_FilmRecords_mergeBuiltIns(0);
        film_user_publish();
    }
}

/* ---- the lists ---- */

void FM_FilmRecords_offer(bool offered)
{
    static bool registered;
    if (offered && !registered) {
        registered = true;
        film_register_cards();
        return;
    }
    film_cards_enabled = offered;
    film_user_publish();
}

/* ---- loading ---- */

/* Parse a document into film. */
static int parse(struct film_user *film, const char *name, const char *text, int length)
{
    memset(film, 0, sizeof *film);
    film->id = (unsigned int)FM_FilmDocument_id(name);
    strcpy(film->file, name);
    return FM_FilmDocument_parse(film, text, length);
}

void FM_FilmRecords_begin(void)
{
    filling = true;
    film_users.count = 0;
    FM_FilmPicker_releaseFilms();
}

int FM_FilmRecords_fill(unsigned int slot, const char *name, const char *text, int length)
{
    int parsed = parse(&film_users.films[slot], name, text, length);
    if (parsed && parsed != -16) film_users.films[slot].id = 0;
    return parsed;
}

void FM_FilmRecords_finish(unsigned int count)
{
    filling = false;
    film_users.count = FM_FilmRecords_mergeBuiltIns(count);
    film_user_publish();
}

void FM_FilmRecords_fail(void)
{
    filling = false;
    if (!film_users.count && FM_filmBuiltIns.count) FM_FilmRecords_finish(0);
}

/* Film `id` was saved or removed: a built-in's number ends as a full scan
 * would leave it, an identical file being the built-in again and a removed
 * one bringing it back. */
static void publish_changed(unsigned int id)
{
    if (is_built_in(id))
        film_users.count = FM_FilmRecords_mergeBuiltIns(film_users.count);
    film_user_publish();
}

int FM_FilmRecords_replace(const char *name, const char *text, int length)
{
    unsigned int id = (unsigned int)FM_FilmDocument_id(name);
    int parsed = parse(&refreshed, name, text, length);
    if (parsed == -16) return -16;
    if (parsed == 0)
        parsed = film_user_store(&refreshed);
    else
        film_user_remove(id);
    publish_changed(id);
    return parsed;
}

void FM_FilmRecords_remove(unsigned int id)
{
    film_user_remove(id);
    publish_changed(id);
}

/* ---- the film being saved or removed ---- */

int FM_FilmRecords_hold(const struct film_user *film, char file[FM_FILM_FILE_NAME])
{
    if (FM_FilmDocument_id(film->file) != (int)film->id) return -1;
    held = *film;
    strcpy(file, held.file);
    return (int)held.id;
}

int FM_FilmRecords_holdLoaded(unsigned int id, char file[FM_FILM_FILE_NAME])
{
    const struct film_user *film = film_user_find(id);
    return !film || film->builtin ? -1 : FM_FilmRecords_hold(film, file);
}

int FM_FilmRecords_format(FM_FilmFormat format, const char *source, char *out, int capacity)
{
    return format(&held, source, out, capacity);
}

bool FM_FilmRecords_readBack(void)
{
    return FM_FilmDocument_same(&refreshed, &held);
}

#ifndef XPP_STILL_CAPTURE_FILM_OFFSET
/* This camera develops with no table of cubes (lut_companion.c). */
unsigned int FM_FilmLut_bytes(void) { return 0; }
int FM_FilmLut_start(struct FM_CardioJob *job, const char *folder, const char *name)
{ (void)job; (void)folder; (void)name; return -1; }
int FM_FilmLut_finish(const struct FM_CardioJob *job, unsigned int id, const char *document, unsigned int length)
{ (void)job; (void)id; (void)document; (void)length; return -1; }
int FM_FilmLut_forget(unsigned int id) { (void)id; return 1; }
int FM_FilmLut_clear(void) { return 1; }
#endif
