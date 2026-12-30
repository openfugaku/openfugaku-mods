#ifndef FM_FILM_RECORDS_H
#define FM_FILM_RECORDS_H

/* What films/files asks of the camera's film records. No record's layout is
 * needed here: struct film_user is the picker's (film_sims.h). */

#include <stdbool.h>

struct FM_CardioJob;
struct film_user;

/* A film file's number, and its size limits: 8.3 plus terminator. */
#define FM_FILM_FIRST 200u
#define FM_FILM_LAST 215u
#define FM_FILM_FILE_NAME 13
#define FM_FILM_DOCUMENT_BYTES 4096

/* NNN*.JSN/.JSO -> NNN in FM_FILM_FIRST..LAST, else -1. */
int FM_FilmDocument_id(const char *name);

/* Writes the document of `film` to out: `source` is the text of the file it
 * was opened from, or NULL, and may be `out` itself. Returns its length, -16
 * to be asked again, or another negative error. */
typedef int (*FM_FilmFormat)(const struct film_user *film, const char *source, char *out, int capacity);

/* How many films can be loaded at once. */
unsigned int FM_FilmRecords_capacity(void);
enum FM_FilmRecordKind { FM_FILM_RECORD_NONE, FM_FILM_RECORD_FILE, FM_FILM_RECORD_BUILT_IN };
enum FM_FilmRecordKind FM_FilmRecords_kind(unsigned int id);

/* A full load: begin, fill slot 0, 1, ... from documents in number order (0,
 * -16 while the JSON workspace is busy, or another error: the slot is free
 * again), then finish with the number filled, or fail. */
void FM_FilmRecords_begin(void);
int FM_FilmRecords_fill(unsigned int slot, const char *name, const char *text, int length);
void FM_FilmRecords_finish(unsigned int count);
void FM_FilmRecords_fail(void);

/* One film's file was read again: its record is replaced, or goes when the
 * document is not a film. Results as fill. */
int FM_FilmRecords_replace(const char *name, const char *text, int length);
void FM_FilmRecords_remove(unsigned int id);

/* Keep a copy of the film to save, or of a loaded film to remove: its number
 * and file name, or -1 when it has no proper one. */
int FM_FilmRecords_hold(const struct film_user *film, char file[FM_FILM_FILE_NAME]);
int FM_FilmRecords_holdLoaded(unsigned int id, char file[FM_FILM_FILE_NAME]);
int FM_FilmRecords_format(FM_FilmFormat format, const char *source, char *out, int capacity);
/* The document last replaced holds the film kept. */
bool FM_FilmRecords_readBack(void);

/* Film documents compiled into the firmware (films/files FM_FilmFiles_addBuiltIns). */
struct FM_FilmBuiltInText {
    const char *file;                   /* NNN*.JSN: the ID and identity */
    const unsigned char *text;
    unsigned int length;
};
void FM_FilmRecords_addBuiltIns(const struct FM_FilmBuiltInText *texts, unsigned int count);
/* Whether SD card films are in the lists. */
void FM_FilmRecords_offer(bool offered);

/* A film file may come with a table of cubes, NNN*.LUT beside NNN*.JSN: its
 * size, 0 where the camera develops with none. start: 1 submitted, 0 busy, -1
 * no memory. The others: 0 to be asked again. */
unsigned int FM_FilmLut_bytes(void);
int FM_FilmLut_start(struct FM_CardioJob *, const char *folder, const char *name);
int FM_FilmLut_finish(const struct FM_CardioJob *, unsigned int id, const char *document, unsigned int length);
int FM_FilmLut_forget(unsigned int id);
int FM_FilmLut_clear(void);

#endif
