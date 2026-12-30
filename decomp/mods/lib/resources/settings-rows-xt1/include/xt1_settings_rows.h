#ifndef XT1_SETTINGS_ROWS_H
#define XT1_SETTINGS_ROWS_H

#include <stddef.h>
#include <stdint.h>

/* Native child rows are pairs of 32-bit key and child pointer. The capacity
 * includes the end row. Ordinary value rows have null child pointers.
 * Records are packed 20-byte X-T1 records; record_bytes describes the full
 * destination, including one fallback record when the list is empty.
 * Build only before entering the list or while the UI is paused. */
int xt1_setting_choice_rows(unsigned int id, uint32_t *children,
                            unsigned int capacity, void *records,
                            size_t record_bytes);

#endif
