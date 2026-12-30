/* One picture by the plain passes as the camera calls them, and by the lanes on a crew of one processor that hands the
 * rows to the lanes in turn: test_lanes_arm.py runs both on an emulated Cortex-A7. */
#include "fm_halation_lanes.h"
#include "xpp_halation.h"

int plain_picture(const struct x70_halo_raster *p, const struct x70_halo_tables *t, const struct x70_halo_workspace *w,
    unsigned int *accumulators);
int lanes_picture(const struct x70_halo_raster *p, const struct x70_halo_tables *t, void *block, unsigned int bytes, int check);
void xpp_halo_extract_rows(const struct x70_halo_raster *, const struct x70_halo_tables *, const struct x70_halo_workspace *,
    unsigned int first, unsigned int end, unsigned int *accumulators);

int plain_picture(const struct x70_halo_raster *p, const struct x70_halo_tables *t, const struct x70_halo_workspace *w,
    unsigned int *accumulators)
{
    unsigned int k, mw, mh;
    int lit = 0;
    if (x70_halo_cells(p, t, &mw, &mh) || x70_halo_extract(p, t, w, 0, 0, accumulators))
        return -1;
    for (k = 0; k < p->height; k += 16)
        xpp_halo_extract_rows(p, t, w, k, k + 16 < p->height ? k + 16 : p->height, accumulators);
    for (k = 0; k < X70_HALO_MASK_STEPS && lit >= 0; ++k)
        lit = x70_halo_mask_step(p, t, w, k);
    if (lit > 0)
        for (k = 0; k <= mh; ++k)
            (void)x70_halo_composite(p, t, w, k, 1);
    return lit;
}

static int in_turn(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    unsigned int k;
    (void)crew;
    (void)bytes;
    for (k = 0; k < rows; ++k) {
        struct FM_RowLane lane = {k % FM_HALO_LANES, 0};
        work(job, k, k + 1, &lane);
    }
    return 1;
}

/* The lit cells, or -1; with `check`, -2 when a byte differed from the plain loop's. */
int lanes_picture(const struct x70_halo_raster *p, const struct x70_halo_tables *t, void *block, unsigned int bytes, int check)
{
    const struct FM_RowCrew crew = {in_turn};
    struct FM_HaloLanes *l = FM_HaloLanes_open(p, t, block, bytes, check, 0);
    int lit = 0;
    if (!l || !FM_HaloLanes_extract(l, &crew))
        return -1;
    if (FM_HaloLanes_source(l, &crew) > 0) {
        if (!FM_HaloLanes_spread(l, &crew))
            return -1;
        lit = FM_HaloLanes_light(l, &crew);
    }
    if (lit > 0 && !FM_HaloLanes_composite(l, &crew, 0, l->rows + 1))
        return -1;
    return FM_HaloLanes_bad(l) ? -2 : lit;
}
