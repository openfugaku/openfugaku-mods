/* Reads of the table of cubes beside a film file run on the film loader's task. Retain aligned
 * heap storage while native I/O owns it, including after abandonment.
 * Stills copy once to their scoped workspace while holding the cache lock. */
#pragma GCC target("general-regs-only")
#include <stdint.h>
#include <string.h>
#include "x70mod.h"
#include "film_sims.h"
#include "fm_cardio.h"
#include "fm_card_film_lut.h"
#include "x70_checksum.h"
#include "fm_caches.h"
#include "fm_film_lut_reader.h"

extern void *malloc(size_t);
extern void free(void *);

#define ALIGNMENT 64u
#define READ_BYTES ((FM_CARD_FILM_LUT_BYTES + 1u + ALIGNMENT - 1u) & ~(ALIGNMENT - 1u))
#define LUT_MAGIC 0x314c4d46u /* FML1 */

struct FM_FilmLutBlob {
    unsigned int magic, film_crc, nodes_crc, count;
    unsigned int nodes[FM_CARD_FILM_LUT_NODES];
};

static struct FM_FilmLutRead card_pending;
static struct FM_FilmLutRead cache[FILM_USER_LAST - FILM_USER_FIRST + 1];
static struct FM_FilmLutRead selected[2];
static unsigned int lock;
_Static_assert(sizeof(struct FM_FilmLutBlob) == FM_CARD_FILM_LUT_BYTES, "Film LUT wire layout");

static struct FM_FilmLutRead *slot(unsigned int id)
{
    if (id - FM_PREPARED_LUT_FIRST < sizeof selected / sizeof *selected)
        return &selected[id - FM_PREPARED_LUT_FIRST];
    return id - FILM_USER_FIRST <= FILM_USER_LAST - FILM_USER_FIRST ? &cache[id - FILM_USER_FIRST] : NULL;
}

static int current(const struct FM_FilmLutRead *entry)
{
    return entry->blob && entry->epoch == FM_Cardio_mediaEpochSeen();
}

int FM_CardFilmLut_available(unsigned int id)
{
    struct FM_FilmLutRead *entry = slot(id);
    if (!entry || !__sync_bool_compare_and_swap(&lock, 0, 1))
        return 0;
    int valid = current(entry);
    __sync_lock_release(&lock);
    return valid;
}

int FM_CardFilmLut_copy(unsigned int id, unsigned int nodes[FM_CARD_FILM_LUT_NODES])
{
    struct FM_FilmLutRead *entry = slot(id);
    if (!entry || !__sync_bool_compare_and_swap(&lock, 0, 1))
        return 0;
    int valid = current(entry);
    if (valid)
        memcpy(nodes, entry->blob->nodes, sizeof entry->blob->nodes);
    __sync_lock_release(&lock);
    return valid;
}

unsigned int FM_CardFilmLut_crc(unsigned int id) { return FM_FilmLutRead_nodesCrc(id); }

unsigned int FM_FilmLutRead_nodesCrc(unsigned int id)
{
    struct FM_FilmLutRead *entry = slot(id);
    return entry && current(entry) ? entry->blob->nodes_crc : 0;
}

int FM_FilmLutRead_start(struct FM_FilmLutRead *pending, struct FM_CardioJob *job,
                         const char *folder, const char *name)
{
    if (!pending->base) {
        pending->base = malloc(READ_BYTES + ALIGNMENT - 1u);
        if (!pending->base)
            return -1;
        pending->blob = (void *)(((uintptr_t)pending->base + ALIGNMENT - 1u) & ~(uintptr_t)(ALIGNMENT - 1u));
        pending->epoch = FM_Cardio_mediaEpochSeen();
    }
    FM_Caches_transfer(pending->blob, READ_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    return FM_Cardio_read(job, folder, name, (char *)pending->blob, READ_BYTES) == 0;
}

int FM_FilmLutRead_discard(struct FM_FilmLutRead *pending)
{
    if (pending->base && FM_Cardio_transferPending())
        return 0;
    if (pending->base)
        free(pending->base);
    *pending = (struct FM_FilmLutRead){0};
    return 1;
}

int FM_FilmLutRead_finish(struct FM_FilmLutRead *pending, const struct FM_CardioJob *job,
                          unsigned int id, unsigned int crc)
{
    struct FM_FilmLutRead *entry = slot(id);
    struct FM_FilmLutBlob *blob = pending->blob;
    if (FM_Cardio_transferPending())
        return 0;
    if (!entry || !current(pending) || job->state != FM_CARDIO_DONE || job->length != (int)sizeof *blob)
        return FM_FilmLutRead_discard(pending) ? -1 : 0;
    FM_Caches_transfer(blob, READ_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    if (blob->magic != LUT_MAGIC || blob->film_crc != crc || blob->count != FM_CARD_FILM_LUT_NODES ||
        x70_crc32(blob->nodes, sizeof blob->nodes) != blob->nodes_crc ||
        !FM_FilmLutNodesValid(blob->nodes))
        return FM_FilmLutRead_discard(pending) ? -1 : 0;
    if (!__sync_bool_compare_and_swap(&lock, 0, 1))
        return 0;
    void *old = entry->base;
    *entry = *pending;
    *pending = (struct FM_FilmLutRead){0};
    __sync_lock_release(&lock);
    if (old)
        free(old);
    return 1;
}

unsigned int FM_FilmLut_bytes(void) { return FM_CARD_FILM_LUT_BYTES; }

int FM_FilmLut_start(struct FM_CardioJob *job, const char *folder, const char *name)
{
    return FM_FilmLutRead_start(&card_pending, job, folder, name);
}

int FM_FilmLut_finish(const struct FM_CardioJob *job, unsigned int id, const char *document, unsigned int length)
{
    return FM_FilmLutRead_finish(&card_pending, job, id, x70_crc32(document, length));
}

int FM_FilmLut_forget(unsigned int id)
{
    struct FM_FilmLutRead *entry = slot(id);
    if (!entry || !__sync_bool_compare_and_swap(&lock, 0, 1))
        return 0;
    void *old = entry->base;
    *entry = (struct FM_FilmLutRead){0};
    __sync_lock_release(&lock);
    if (old)
        free(old);
    return 1;
}

int FM_FilmLut_clear(void)
{
    if (!FM_FilmLutRead_discard(&card_pending))
        return 0;
    for (unsigned int id = FILM_USER_FIRST; id <= FILM_USER_LAST; ++id)
        if (!FM_FilmLut_forget(id))
            return 0;
    return 1;
}
