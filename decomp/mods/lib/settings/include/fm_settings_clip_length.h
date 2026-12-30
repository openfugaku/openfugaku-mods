#ifndef FM_SETTINGS_CLIP_LENGTH_H
#define FM_SETTINGS_CLIP_LENGTH_H

#include <stdbool.h>
#include <stddef.h>

/* CLIP LENGTH choices in saved order: 0 stock, 1 29:59, 2 unlimited. */
enum { FM_CLIP_LENGTH_STOCK, FM_CLIP_LENGTH_29_59, FM_CLIP_LENGTH_UNLIMITED, FM_CLIP_LENGTH_CHOICES };

struct x70_json_writer;
bool FM_ClipLengthDecode(const char *text, size_t length, int *choice);
int FM_ClipLengthEncode(int choice, struct x70_json_writer *writer);

#endif
