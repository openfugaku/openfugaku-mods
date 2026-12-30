#ifndef FM_IMAGE_SCALE_H
#define FM_IMAGE_SCALE_H

/* The resize engine (EXR II FFF650), or the CPU where a body's engine cannot (X-Processor Pro), on packed Y0 Y1 Cb Cr
 * pictures, about the picture's center:
 *
 *     output at (center + d) = source at (center + d * scale / 4096)
 *
 * so a scale under 4096 enlarges. The source and the output are the same size. With a scale over 4096 the source ends
 * before the output does: the engine writes only the middle and leaves FM_ImageScale_inset pixels at each border
 * alone. The engine reads and writes DRAM: the caller cleans the source and invalidates its copies of the output. */
#define FM_IMAGE_SCALE_ONE 4096u

struct FM_ImageScaleJob {
    const void *source;                 /* 16-byte aligned, as output; they do not overlap */
    void *output;
    unsigned int pitch;                 /* bytes between rows of both, a multiple of 32 */
    unsigned int width, height;         /* pixels, multiples of 16 and 2; the EXR II engine takes multiples of 32 and 16 */
    unsigned int scale;                 /* 3/4 to 5/4 of FM_IMAGE_SCALE_ONE */
};

/* Pixels at each side of a `size` wide or high picture that a job with this scale does not write. */
unsigned int FM_ImageScale_inset(unsigned int size, unsigned int scale);

/* Scales the picture and waits, from a task. 0 when the job is not well formed or the engine does not finish in time;
 * it is returned to stock either way. */
int FM_ImageScale_run(const struct FM_ImageScaleJob *job, unsigned int milliseconds);

/* Copies `from`, 4-byte aligned and laid out as the job's output, into the output's border that the job leaves alone,
 * `extra` pixels wider at each side, so that the output holds no stale pixels. */
void FM_ImageScale_fillBorder(const struct FM_ImageScaleJob *job, const void *from, unsigned int extra);

#endif
