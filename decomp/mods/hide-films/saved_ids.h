#ifndef HIDE_FILMS_SAVED_IDS_H
#define HIDE_FILMS_SAVED_IDS_H

#include <stdbool.h>
#include "fm_films.h"

struct x70_json_writer;

/* The saved hidden set, {"hidden":[ids]}: film ids mean the same on every camera. */
struct saved_ids {
    unsigned int films[FM_FILMS_ID_LIMIT / 32]; /* bit n: film n */
    bool listed;                        /* the array is there; without it the films that start hidden are */
    unsigned char kept_count;
    unsigned short kept[16];            /* ids above lib/films' limit, written back as they were */
};
/* False, with *saved unchanged, for malformed text and an id listed twice. */
bool HideFilms_decodeIds(const char *text, int length, struct saved_ids *saved);
/* Returns the writer's error. */
int HideFilms_encodeIds(const struct saved_ids *saved, struct x70_json_writer *writer);

#endif
