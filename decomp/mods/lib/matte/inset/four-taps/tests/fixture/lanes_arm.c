/* The lanes on a crew of one processor that hands the jobs to the lanes in turn: test_lanes_arm.py runs them, and the
 * same filter on its own, on an emulated Cortex-A7. */
#include "fm_matte_lanes.h"

size_t plain_bytes(const struct FM_crop_layout *layout);
int plain_picture(const struct FM_crop_layout *layout, void *pixels, size_t pitch, void *work, size_t bytes);
int lanes_picture(const struct FM_crop_layout *layout, void *pixels, size_t pitch, void *work, size_t bytes);

size_t plain_bytes(const struct FM_crop_layout *layout)
{
    struct FM_MatteInset inset;
    return FM_Matte_insetPlan(*layout, &FM_Matte_fourTaps, &inset) ? FM_Matte_insetScratch(&inset) : 0;
}

int plain_picture(const struct FM_crop_layout *layout, void *pixels, size_t pitch, void *work, size_t bytes)
{
    const size_t rows = layout->window.top + layout->window.height, others = layout->picture.top + layout->picture.height;
    return FM_Matte_inset(pixels, pitch * (rows > others ? rows : others), pitch, *layout, &FM_Matte_fourTaps, 235, work,
                          bytes) ? 0 : -1;
}

static int in_turn(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    (void)crew;
    (void)bytes;
    for (unsigned int k = 0; k < rows; ++k) {
        struct FM_RowLane lane = {k % FM_MATTE_LANES, 0};
        work(job, k, k + 1, &lane);
    }
    return 1;
}

int lanes_picture(const struct FM_crop_layout *layout, void *pixels, size_t pitch, void *work, size_t bytes)
{
    const struct FM_RowCrew crew = {in_turn};
    struct FM_MatteLanes *l = FM_MatteLanes_open(pixels, pitch, layout, 235, work, bytes, 0, 0);
    if (!l || !FM_MatteLanes_run(l, &crew, 100000))
        return -1;
    return (int)FM_MatteLanes_left(l);
}
