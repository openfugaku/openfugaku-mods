#include <stdint.h>
#include "fm_image_scale_platform.h"

#define INSET_STEP 16u /* the output's first byte is 16-byte aligned, its width a multiple of 16 */

unsigned int FM_ImageScale_inset(unsigned int size, unsigned int scale)
{
    unsigned int inset = 0;
    while (size > 2u * inset + 1u && (size - 2u * inset - 1u) * scale > (size - 1u) * FM_IMAGE_SCALE_ONE)
        inset += INSET_STEP;
    return inset;
}

int FM_ImageScale_run(const struct FM_ImageScaleJob *job, unsigned int milliseconds)
{
    uintptr_t source = (uintptr_t)job->source, output = (uintptr_t)job->output;
    unsigned int bytes = job->pitch * job->height;
    if (!source || !output || source % 16u || output % 16u || job->pitch % 32u || job->pitch < job->width * 2u || job->pitch > 32768u ||
        !job->width || job->width % 16u || !job->height || job->height % 2u || job->height > 8192u ||
        job->scale < FM_IMAGE_SCALE_ONE * 3u / 4u || job->scale > FM_IMAGE_SCALE_ONE * 5u / 4u ||
        (source < output + bytes && output < source + bytes))
        return 0;
    return FM_ImageScalePlatform_run(job, FM_ImageScale_inset(job->width, job->scale),
                                     FM_ImageScale_inset(job->height, job->scale), milliseconds);
}

static void copy_words(unsigned int *out, const unsigned int *in, unsigned int words)
{
    while (words--)
        *out++ = *in++;
}

void FM_ImageScale_fillBorder(const struct FM_ImageScaleJob *job, const void *from, unsigned int extra)
{
    unsigned int across = FM_ImageScale_inset(job->width, job->scale) + extra, down = FM_ImageScale_inset(job->height, job->scale) + extra;
    unsigned int row = job->width / 2u, side = (across < job->width / 2u ? across + 1u : job->width / 2u) / 2u, y;
    for (y = 0; y < job->height; ++y) { /* in words of two pixels */
        unsigned int *out = (unsigned int *)((unsigned char *)job->output + y * job->pitch);
        const unsigned int *in = (const unsigned int *)((const unsigned char *)from + y * job->pitch);
        if (y < down || y >= job->height - down)
            copy_words(out, in, row);
        else {
            copy_words(out, in, side);
            copy_words(out + row - side, in + row - side, side);
        }
    }
}
