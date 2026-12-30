/* X-Processor 5 film table slots.
 *
 * The firmware keeps four stored tables (film_tables, from section 4 of the
 * SD card's boot image, which is a flat image of RAM from address 0) and
 * builds two sets of seven buffers from them: unpacked copies
 * (film_table_sources) and the packed buffers the image processor reads
 * (film_table_hardware). Index 1..3 is a slot's plain table; 5 and 6 are the
 * toned tables of slots 1 and 2, and 4 that of slot 3. Live view rebuilds its
 * table from the stored one on every frame; stills read the packed buffers.
 *
 * Install writes the staged table to the stored table, and packs it into the
 * slot's plain and toned buffers. The firmware's own toned table is the
 * stored one through the MONOCHROMATIC COLOR toning law; a replaced table is
 * used untoned. */
#include "x70mod.h"
#include <stdint.h>
#include <string.h>
#include "api.h"
#include "../include/fm_film_table_slots.h"

static int toned_index(int slot)
{
    return slot == 1 ? 5 : slot == 2 ? 6 : 4;
}

int FM_FilmTableSlot_count(void)
{
    return (int)film_table_count;
}

void *FM_FilmTableSlot_staging(int slot)
{
    if (slot <= 0 || slot >= FM_FilmTableSlot_count() || slot > 3) return 0;
    return film_table_sources[slot];
}

static void pack(const void *table, int index)
{
    void *hardware = film_table_hardware[index];
    if (!hardware) return;
    film_table_pack(table, hardware);
    (void)dma_cache_sync_range(hardware, FM_FILM_TABLE_BYTES);
}

/* Section 4 is mapped read-only; the configuration store loader maps its own
 * data the same way. Flags 7 (read, write, execute) are the flags an X-T5
 * 4.31 module used on the camera for the same stored tables. */
enum { PAGE = 0x1000u, MAP_READ_WRITE_EXECUTE = 7u };

static int writable(uint8_t *start, uint32_t bytes)
{
    uintptr_t page = (uintptr_t)start & ~(uintptr_t)(PAGE - 1u);
    for (; page < (uintptr_t)start + bytes; page += PAGE)
        if (fuji_native_map_memory(page, PAGE, MAP_READ_WRITE_EXECUTE)) return 0;
    return 1;
}

int FM_FilmTableSlot_install(int slot)
{
    uint8_t *staged = FM_FilmTableSlot_staging(slot);
    uint8_t *stored = film_tables + (uint32_t)slot * FM_FILM_TABLE_BYTES;
    if (!staged || !FM_FilmTableSlot_valid(staged, FM_FILM_TABLE_BYTES) ||
        !writable(stored, FM_FILM_TABLE_BYTES))
        return -1;
    memcpy(stored, staged, FM_FILM_TABLE_BYTES);
    if (film_table_sources[toned_index(slot)])
        memcpy(film_table_sources[toned_index(slot)], staged, FM_FILM_TABLE_BYTES);
    pack(staged, slot);
    pack(staged, toned_index(slot));
    return 0;
}

const void *FM_FilmTableSlot_stock(int slot)
{
    if (slot <= 0 || slot >= FM_FilmTableSlot_count() || slot > 3) return 0;
    return film_tables + (uint32_t)slot * FM_FILM_TABLE_BYTES;
}
