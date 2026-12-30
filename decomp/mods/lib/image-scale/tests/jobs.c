#include "fm_image_scale_platform.h"
#include <assert.h>

static unsigned int inset[2], runs;

int FM_ImageScalePlatform_run(const struct FM_ImageScaleJob *job, unsigned int inset_x, unsigned int inset_y,
                              unsigned int milliseconds)
{
    (void)job;
    inset[0] = inset_x;
    inset[1] = inset_y;
    ++runs;
    return milliseconds == 5u;
}

int main(void)
{
    static unsigned char memory[2][64 * 256] __attribute__((aligned(32)));
    const struct FM_ImageScaleJob good = {memory[0], memory[1], 256, 128, 64, 4034};
    struct FM_ImageScaleJob job = good;

    assert(FM_ImageScale_run(&job, 5) && !inset[0] && !inset[1] && !FM_ImageScale_run(&job, 6));
    job.scale = 4200; /* 127 * 4096 / 4200 + 1 = 124.9 pixels hold 112, 62.4 rows hold 32 */
    assert(FM_ImageScale_run(&job, 5) && inset[0] == 16 && inset[1] == 16);
    assert(!FM_ImageScale_inset(4896, 4096) && FM_ImageScale_inset(4896, 4097) == 16 && FM_ImageScale_inset(4896, 4160) == 48);
    runs = 0;
    job = good, job.scale = 3000;
    assert(!FM_ImageScale_run(&job, 5));
    job = good, job.width = 120;
    assert(!FM_ImageScale_run(&job, 5));
    job = good, job.height = 63;
    assert(!FM_ImageScale_run(&job, 5) && !runs);
    job = good, job.height = 56; /* 3008x1688, S 16:9 */
    assert(FM_ImageScale_run(&job, 5) && runs-- == 1);
    job = good, job.output = memory[0] + 256;
    assert(!FM_ImageScale_run(&job, 5));
    job = good, job.source = memory[0] + 8;
    assert(!FM_ImageScale_run(&job, 5) && !runs);
    return 0;
}
