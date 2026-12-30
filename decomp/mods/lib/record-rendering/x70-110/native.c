#include "x70mod.h"
#include "x70_record_rendering.h"
#include "settings/profile_tables.h"

extern void record_current_configure_processing_profile(void *, void *, unsigned int, unsigned int);
extern void capture_populate_processing_settings(void *, unsigned int, unsigned int,
    const void *, const void *, const void *, const void *, const void *, const void *,
    const void *, const void *, const void *, const void *, int);

X70_SHARED static struct {
    unsigned int generation, retained;
    struct profile_block534_record profile;
} rendering;

int x70_record_rendering_begin(unsigned int generation)
{
    if (!generation) return -22;
    if (rendering.generation) return -16;
    rendering.retained = 0;
    __sync_synchronize();
    rendering.generation = generation;
    return 0;
}

int x70_record_rendering_end(unsigned int generation)
{
    if (!generation || rendering.generation != generation) return -116;
    rendering.generation = 0;
    __sync_synchronize();
    return 0;
}

int x70_record_rendering_ready(unsigned int generation)
{
    if (!generation || rendering.generation != generation) return -116;
    return rendering.retained != 0;
}

void x70_record_rendering_populate(void *capture, unsigned int operation, unsigned int related,
    const void *slot2, const void *slot3, const void *slot4, const void *slot5,
    const void *slot7, const void *slot8, const void *slot9, const void *slot11,
    const void *workspace, const void *slot10, int mode)
{
    /* This original caller always supplies slot8. It is a live 28-byte record,
     * not a pointer into a live-view meter cache. The original builder consumes
     * it synchronously. Keep the remaining thirteen arguments unchanged. */
    if (rendering.generation && slot8) {
        if (!rendering.retained) {
            rendering.profile = *(const struct profile_block534_record *)slot8;
            __sync_synchronize();
            rendering.retained = 1;
        }
        slot8 = &rendering.profile;
    }
    capture_populate_processing_settings(capture, operation, related, slot2, slot3,
        slot4, slot5, slot7, slot8, slot9, slot11, workspace, slot10, mode);
}
FM_HOOK_CALL(record_current_configure_processing_profile,
    capture_populate_processing_settings, 1, x70_record_rendering_populate);
