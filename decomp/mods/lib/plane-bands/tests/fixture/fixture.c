/* lib/plane-bands harness entry points: a row-local pass that changes the
 * first row_bytes bytes of each row, a function of the byte, its row and its
 * column. */
#include "x70mod.h"
#include "x70_plane_bands.h"

#define ENTRY __attribute__((section(".text.x70mod_runtime")))   /* kept: called by the harness */
#define BAND_ROWS 2u
#define PITCH_MAX 9888u

X70_SHARED struct FM_CoreJob fixture_core1;
X70_SHARED struct x70_plane_bands_counters fixture_counters;
static unsigned char buffers[2][BAND_ROWS * PITCH_MAX] __attribute__((aligned(32)));
X70_SHARED static unsigned int row_bytes;   /* CPU0 sets it, both cores read it */

static void rows(const void *context, unsigned char *first, unsigned int count, unsigned int stride,
                 unsigned int first_row, unsigned int lane)
{
    unsigned int r, i;
    (void)context;
    (void)lane;
    for (r = 0; r < count; ++r)
        for (i = 0; i < row_bytes; ++i)
            first[r * stride + i] = (unsigned char)(first[r * stride + i] * 3u + first_row + r + i);
}

FM_CORE1_CODE(rows);

X70_SHARED struct x70_plane_bands fixture_bands = {
    &fixture_core1, &fixture_counters,
    {buffers[0], buffers[1]}, BAND_ROWS, sizeof buffers[0],
    rows, 0, 0, 0, 0
};

ENTRY int fixture_run(unsigned char *plane, unsigned int stride, unsigned int bytes, unsigned int height,
                      struct x70_plane_bands_result *result)
{
    row_bytes = bytes;
    return x70_plane_bands_run(&fixture_bands, plane, stride, bytes, height, result);
}

/* Core 1's job over `count` bands, with CPU0's limit past them. */
ENTRY unsigned int fixture_job(unsigned int payload, unsigned int bytes, unsigned int count)
{
    row_bytes = bytes;
    fixture_counters.published = fixture_counters.copied = fixture_counters.claimed = 0;
    fixture_counters.limit = count;
    return x70_plane_bands_job(payload, 32);
}
