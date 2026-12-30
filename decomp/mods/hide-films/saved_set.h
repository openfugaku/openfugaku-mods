#ifndef FM_HIDE_FILMS_SAVED_SET_H
#define FM_HIDE_FILMS_SAVED_SET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct x70_json_writer;
bool FM_HideFilmsDecode(const char *, size_t, uint32_t *);
int FM_HideFilmsEncode(uint32_t, struct x70_json_writer *);

#endif
