/* Moves a frame into the first frame's place (lib/still-align) on the CPU. The
 * planes belong to stock's still engines, so the data cache is cleaned and
 * invalidated on both sides of the CPU's work. */
#include "x70mod.h"
#include "fm_still_align.h"
#include "fm_memory_map.h"
#include "burst.h"

extern int xpp_dcache_clean_invalidate_both(void);
extern int dispatch_delay_request(int ticks);

enum { ROWS_PER_TURN = 200 };       /* then other tasks run */

static struct FM_StillPicture reference;
static uint8_t *first_luma, *luma, *scratch;

X70_SHARED struct FM_StillFit FM_BurstAverage_fit;     /* the latest frame's */

/* Stock may change how its memory is mapped: every plane is checked before the CPU touches it. */
static int mapped(uint32_t address, unsigned int bytes)
{
    struct FM_MemoryMapRun run;
    for (; bytes; address += run.bytes, bytes -= run.bytes)
        if (!FM_MemoryMap_describe((const void *)address, bytes, &run) || !run.mapped || !run.normal ||
            !run.readable || !run.writable || run.physical != address) return 0;
    return 1;
}

static int picture_at(const struct x70_image_plane *plane, struct FM_StillPicture *picture)
{
    *picture = (struct FM_StillPicture){(uint8_t *)plane->address, plane->row_bytes / 2, plane->rows,
                                        plane->pitch};
    if (picture->width > FM_STILL_ALIGN_MAX_WIDTH || picture->height > FM_STILL_ALIGN_MAX_HEIGHT)
        return -34;
    return mapped(plane->address, plane->pitch * plane->rows) ? 0 : -14;
}

static void reduce(const struct FM_StillPicture *picture, uint8_t *out)
{
    unsigned int row, rows = picture->height / FM_STILL_ALIGN_REDUCTION, turn;
    for (row = 0; row < rows; row += turn) {
        turn = rows - row < ROWS_PER_TURN ? rows - row : ROWS_PER_TURN;
        FM_StillAlign_luma(picture, out, row, turn);
        (void)dispatch_delay_request(1);
    }
}

int FM_BurstAverage_placeReference(const struct x70_image_plane *first, unsigned char *work)
{
    int error = picture_at(first, &reference);
    unsigned int bytes = 2 * FM_STILL_ALIGN_LUMA_BYTES + FM_STILL_ALIGN_SCRATCH_BYTES;
    first_luma = work;
    luma = first_luma + FM_STILL_ALIGN_LUMA_BYTES;
    scratch = luma + FM_STILL_ALIGN_LUMA_BYTES;
    if (error) return error;
    if (!mapped((uint32_t)work, bytes)) return -14;
    if (xpp_dcache_clean_invalidate_both()) return -5;
    reduce(&reference, first_luma);
    return 0;
}

int FM_BurstAverage_place(const struct x70_image_plane *frame, const struct x70_image_plane *output)
{
    struct FM_StillPicture in, out;
    unsigned int row, turn;
    int error = picture_at(frame, &in);
    if (!error) error = picture_at(output, &out);
    if (error) return error;
    if (xpp_dcache_clean_invalidate_both()) return -5;
    reduce(&in, luma);
    switch (FM_StillAlign_fit(first_luma, luma, in.width, in.height, scratch, &FM_BurstAverage_fit)) {
    case FM_STILL_ALIGNED: return IN_PLACE;
    case FM_STILL_UNRELATED: return NO_MATCH;
    default: break;
    }
    for (row = 0; row < in.height; row += turn) {
        turn = in.height - row < ROWS_PER_TURN ? in.height - row : ROWS_PER_TURN;
        FM_StillAlign_rows(&reference, &in, &out, FM_BurstAverage_fit.matrix, row, turn);
        (void)dispatch_delay_request(1);
    }
    return xpp_dcache_clean_invalidate_both() ? -5 : MOVED;
}
