#ifndef XT1_CHOICE_RECORDS_H
#define XT1_CHOICE_RECORDS_H

#include <stddef.h>
#include <stdint.h>

#define XT1_CHOICE_RECORD_WORDS 5u
#define XT1_CHOICE_RECORD_BYTES (XT1_CHOICE_RECORD_WORDS * 4u)
#define XT1_CHOICE_LABEL_WORD 1u

/* Build ordinary XT1 choice rows. The record is zero-filled except for its
 * word-1 label resource; auxiliary word semantics are intentionally unused.
 * The label array and destination must not overlap. */
int xt1_choice_records_write(void *destination, size_t capacity_bytes,
                             const uint32_t *label_resources,
                             size_t label_count);

#endif
