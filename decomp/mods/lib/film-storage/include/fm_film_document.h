#ifndef FM_FILM_DOCUMENT_H
#define FM_FILM_DOCUMENT_H

/* The film document, NNN*.JSN (settings/schemas): reading one into the
 * camera's film record, and writing one. */

#include <stdbool.h>
#include "film_sims.h"
#include "fm_film_live_recipe.h"
#include "fm_film_records.h"

/* Parse one document: 0 and *film filled, -16 while the JSON workspace is
 * busy, or another negative error. `id` and `file` come from the file name. */
int FM_FilmDocument_parse(struct film_user *film, const char *text, int length);
/* "NNN" + up to five letters or digits of the name + ".JSN"; its length. */
int FM_FilmDocument_fileName(const struct film_user *film, char out[FILM_FILE_NAME_MAX]);
/* The whole document, padded with newlines to FILM_TEXT_SIZE - 2 bytes, since
 * stock's open may keep a longer file's size (an FM_FilmFormat). */
int FM_FilmDocument_format(const struct film_user *film, const char *source, char *out, int capacity);
/* The same file, name and look. */
bool FM_FilmDocument_same(const struct film_user *a, const struct film_user *b);

/* Durable film-editor tool source identity. Native source codes are allocated
 * by canonical slug, independent of catalog order or native film values.
 * Built-in SD card films use 0x8000 | ID; 0 means absent/legacy and
 * 0xffff means explicitly edited. */
#define FM_FILM_TOOL_SD_CARD 0x8000u
#define FM_FILM_TOOL_EDITED 0xffffu
unsigned short FM_FilmDocument_toolId(const char *identity);
int FM_FilmDocument_toolName(unsigned short id, char *out, unsigned int capacity);

#endif
