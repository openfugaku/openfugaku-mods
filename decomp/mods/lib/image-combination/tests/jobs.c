/* Only well-formed jobs reach the engine. */
#include <assert.h>
#include "fm_image_combination_platform.h"

static int sums, blends;
int FM_ImageCombinationPlatform_start(const struct FM_ImageCombination *job) { (void)job; ++sums; return 0; }
int FM_ImageCombinationPlatform_startBlend(const struct FM_ImageCombinationBlend *job) { (void)job; ++blends; return 0; }
int FM_ImageCombinationPlatform_poll(void) { return FM_IMAGE_COMBINATION_RUNNING; }
int FM_ImageCombinationPlatform_wait(unsigned int milliseconds) { return (int)milliseconds; }

static _Alignas(16) unsigned char a[64 * 16], b[64 * 16], mask[16 * 6];

int main(void)
{
    const struct FM_ImageCombination sum = {a, 64, 64, 16, 2, {{a, 64, 128}, {b, 64, 128}}};
    const struct FM_ImageCombinationBlend blend = {a, b, 64, 64, 16, mask, 16};
    struct FM_ImageCombination bad_sum = sum;
    struct FM_ImageCombinationBlend bad = blend;

    assert(FM_ImageCombination_start(&sum) == 0 && sums == 1);
    bad_sum.sources[1].weight = 257;
    assert(FM_ImageCombination_start(&bad_sum) == FM_IMAGE_COMBINATION_INVALID && sums == 1);
    assert(FM_ImageCombination_startBlend(&blend) == 0 && blends == 1);
    bad.base = a + 4; /* the engine would start the row 4 bytes early */
    assert(FM_ImageCombination_startBlend(&bad) == FM_IMAGE_COMBINATION_INVALID);
    bad = blend;
    bad.mask_pitch = 8; /* no sample past the row's last */
    assert(FM_ImageCombination_startBlend(&bad) == FM_IMAGE_COMBINATION_INVALID);
    bad = blend;
    bad.rows = 10; /* not a whole number of mask rows */
    assert(FM_ImageCombination_startBlend(&bad) == FM_IMAGE_COMBINATION_INVALID && blends == 1);
    bad.rows = 12; /* the body's own code refuses it where its engine needs 16 */
    assert(FM_ImageCombination_startBlend(&bad) == 0 && blends == 2);
    assert(FM_ImageCombination_poll() == FM_IMAGE_COMBINATION_RUNNING && FM_ImageCombination_wait(7) == 7);
    return 0;
}
