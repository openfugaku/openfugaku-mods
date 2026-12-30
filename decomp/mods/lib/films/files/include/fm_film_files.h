#ifndef FM_FILM_FILES_H
#define FM_FILM_FILES_H

/* The films of the SD card's FUJIMOD\FILMS folder, NNN*.JSN: loading them,
 * saving an edited one with its read-back, and removing one (../README.md).
 * The loaded films are film_users (film_sims.h) and join the registry
 * (fm_films.h) as its SD card films. */

#include <stdbool.h>
#include <target/fm_film_built_in_documents.h>
#include "fm_film_records.h"
#include "fm_film_files_result.h"

/* ---- the catalog ---- */

/* 1 once every film of the SD card in the slot is loaded, with nothing
 * pending: films may be saved and numbers given out only then. */
bool FM_FilmFiles_ready(void);
/* A load, a save or a removal is outstanding. A failed load is not: it is
 * tried again by itself. */
bool FM_FilmFiles_pending(void);
/* Read the folder again; also with the shooting menu open. */
void FM_FilmFiles_reload(void);
/* A page covers every list of films: load, and read a film back, whatever is open under it. */
void FM_FilmFiles_setCovered(bool covered);
/* How many more films fit; 0 while the catalog is not ready. */
unsigned int FM_FilmFiles_room(void);

/* ---- one film's file ---- */

/* Save `film` as film->file. The fields it does not edit come from the file
 * `source`, "" for none. WORKING when it was taken; FM_FilmFiles_result then
 * says how it ends, and the entry in film_users is replaced by what the file
 * reads back as. One save or removal at a time. */
enum FM_FilmFilesResult FM_FilmFiles_save(const struct film_user *film, const char *source, FM_FilmFormat format);
/* A film whose files, NNN*.JSN and the table beside it, another feature has just written: read them into the catalog.
 * Ends as a save does. */
enum FM_FilmFilesResult FM_FilmFiles_adopt(const char *file);
/* Delete a loaded film's file and take the film out. Refused for a built-in. */
enum FM_FilmFilesResult FM_FilmFiles_remove(unsigned int id);
/* The last save's or removal's. */
enum FM_FilmFilesResult FM_FilmFiles_result(void);

/* A number for a new film: the lowest no file or built-in uses, then the
 * lowest of a built-in without a file (the new film replaces it), or -1 when
 * all are used. */
#define FM_FILM_FILES_UNKNOWN (-2)      /* the catalog is not ready */
int FM_FilmFiles_newId(void);
/* The number to save under: the film's own `id` when it has a file (or overrides a
 * built-in) or it is still free, else a new one. */
int FM_FilmFiles_saveId(unsigned int id, bool as_new, bool has_file);

/* ---- built-in films ---- */

/* Film documents compiled into the firmware under an SD card film's number
 * and file name (card-films README "Built-in films"). They join every catalog
 * with no SD card. A file with the same number is ignored when it parses to
 * the same film, and overrides the built-in when it differs. */
/* Nothing, and the documents stay out of the image, on a camera whose own film set has them. */
static inline void FM_FilmFiles_addBuiltIns(const struct FM_FilmBuiltInText *texts, unsigned int count)
{
    if (FILM_BUILT_IN_DOCUMENTS) FM_FilmRecords_addBuiltIns(texts, count);
}
/* The files of the folder one listing shows. */
enum { FM_FILM_FILES_LISTED = 48 };
/* For tests and USB inspection. */
struct FM_FilmFilesState {
    int state, ticks, busy_ticks;
    int listed, seen, candidates, next, loaded, duplicates, rejected, last_error, last_rejected_id;
    int reload_request;
    int reload_in_menu;                 /* a reload asked for may run with the menu open, until the catalog is known */
    int refresh_started;
    int failures, retry_ticks;          /* failed attempts; ticks until the next one */
    bool covered;                       /* FM_FilmFiles_setCovered */
    unsigned int taken;                 /* bit id - FILM_USER_FIRST: a file uses the id */
    unsigned int epoch;                 /* media epoch (fm_cardio.h) of the listing */
};
extern struct FM_FilmFilesState FM_filmFiles;

#endif
