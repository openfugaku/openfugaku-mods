/* Film table slots: a film look as the 3D color table the image processor applies to the
 * films that use one (on X-Processor 5: ETERNA BLEACH BYPASS, NOSTALGIC NEG.
 * and REALA ACE use slots 1, 2 and 3; slot 0 turns the table pass off).
 *
 * A table is 18 x 18 x 18 nodes of 8 bytes: u16 R, G, B and a zero pad, R
 * fastest. The 17 used nodes per axis sit at 0, 256 ... 4096 (stored 4095),
 * values are 12 bits, and the 18th node of each axis is zero.
 *
 * Replacing a slot's table: fill FM_FilmTableSlot_staging(slot) with the
 * table (an SD card read may write it directly), then call
 * FM_FilmTableSlot_install(slot). The staging buffer belongs to the
 * firmware: nothing reads it between builds, so a failed or partial read
 * changes nothing the camera uses until install. The stock table of a slot
 * is FM_FilmTableSlot_stock(slot) until the first install; keep a copy to restore it.
 * Live view takes the new table with its next frame; a still takes it from
 * the next shot. Call from one task at a time. */
#ifndef FM_FILM_TABLE_SLOTS_H
#define FM_FILM_TABLE_SLOTS_H

#include <stdint.h>

#define FM_FILM_TABLE_NODES_PER_AXIS 18u
#define FM_FILM_TABLE_USED_NODES 17u
#define FM_FILM_TABLE_MAX 4095u
#define FM_FILM_TABLE_BYTES (FM_FILM_TABLE_NODES_PER_AXIS * FM_FILM_TABLE_NODES_PER_AXIS * \
                             FM_FILM_TABLE_NODES_PER_AXIS * 8u)

/* 1 when `bytes` bytes at `table` are a table of this format: every value
 * at most 4095, every pad zero and every unused node zero. */
int FM_FilmTableSlot_valid(const void *table, uint32_t bytes);

/* Number of slots, slot 0 included; 0 when the body has none. */
int FM_FilmTableSlot_count(void);

/* The buffer to fill with a table for `slot`, FM_FILM_TABLE_BYTES long; null
 * for slot 0, a slot out of range, or before the firmware built its buffers. */
void *FM_FilmTableSlot_staging(int slot);

/* Applies the staged table of `slot`: 0, or -1 when there is no staging
 * buffer or the staged bytes are not a valid table (nothing changes then). */
int FM_FilmTableSlot_install(int slot);

/* The table the firmware stores for `slot`, FM_FILM_TABLE_BYTES long: the
 * stock table until the first FM_FilmTableSlot_install of that slot, then the
 * installed one. Null for slot 0 or a slot out of range. */
const void *FM_FilmTableSlot_stock(int slot);

#endif
