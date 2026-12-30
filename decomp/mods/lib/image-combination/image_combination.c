#include <stdint.h>
#include "fm_image_combination_platform.h"

static int misaligned(const void *pointer, unsigned int bytes)
{
    return (uintptr_t)pointer % bytes != 0;
}

int FM_ImageCombination_check(const struct FM_ImageCombination *job)
{
    unsigned int i;
    if (!job || !job->count || job->count > FM_IMAGE_COMBINATION_SOURCES || !job->row_bytes || job->row_bytes & 3u ||
        !job->rows || !job->output || job->output_pitch < job->row_bytes)
        return FM_IMAGE_COMBINATION_INVALID;
    for (i = 0; i < job->count; ++i) {
        const struct FM_ImageCombinationSource *source = &job->sources[i];
        if (!source->pixels || source->pitch < job->row_bytes || source->weight < -FM_IMAGE_COMBINATION_WEIGHT_MAX ||
            source->weight > FM_IMAGE_COMBINATION_WEIGHT_MAX)
            return FM_IMAGE_COMBINATION_INVALID;
    }
    return FM_IMAGE_COMBINATION_OK;
}

int FM_ImageCombination_start(const struct FM_ImageCombination *job)
{
    return FM_ImageCombination_check(job) ? FM_IMAGE_COMBINATION_INVALID : FM_ImageCombinationPlatform_start(job);
}

int FM_ImageCombination_startBlend(const struct FM_ImageCombinationBlend *job)
{
    if (!job->row_bytes || job->row_bytes % 32u || !job->rows || job->rows % FM_IMAGE_COMBINATION_MASK_SCALE || misaligned(job->base, 16u) || misaligned(job->picture, 16u) ||
        misaligned(job->mask, 8u) || !job->base || !job->picture || !job->mask || job->pitch < job->row_bytes || job->pitch % 16u ||
        job->mask_pitch <= job->row_bytes / 8u || job->mask_pitch % 8u)
        return FM_IMAGE_COMBINATION_INVALID;
    return FM_ImageCombinationPlatform_startBlend(job);
}

int FM_ImageCombination_poll(void)
{
    return FM_ImageCombinationPlatform_poll();
}

int FM_ImageCombination_wait(unsigned int milliseconds)
{
    return FM_ImageCombinationPlatform_wait(milliseconds);
}
