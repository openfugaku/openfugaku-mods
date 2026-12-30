#include "fm_jpeg_output.h"
#include "jpeg_output_capacity.h"
#include <assert.h>

static unsigned int calls;
static unsigned int twice(unsigned int bytes) { ++calls; return 2 * bytes; }
static unsigned int smaller(unsigned int bytes) { return bytes / 2; }
static unsigned int larger(unsigned int bytes) { return bytes + 100; }
static unsigned int none(unsigned int bytes) { (void)bytes; return 0; }
static unsigned int same(unsigned int bytes) { return bytes; }

int main(void)
{
    assert(FM_StillJpeg_demanded(50, 200) == 50);
    assert(FM_StillJpeg_registerDemand(smaller));
    assert(FM_StillJpeg_demanded(50, 200) == 50);
    assert(FM_StillJpeg_registerDemand(twice));
    assert(FM_StillJpeg_registerDemand(twice));
    assert(FM_StillJpeg_demanded(0, 200) == 0 && !calls);
    assert(FM_StillJpeg_demanded(50, 200) == 100 && calls == 1);
    assert(FM_StillJpeg_registerDemand(larger));
    assert(FM_StillJpeg_registerDemand(none));
    assert(!FM_StillJpeg_registerDemand(same));
    assert(FM_StillJpeg_demanded(50, 200) == 150);
    assert(FM_StillJpeg_demanded(50, 120) == 120);
    assert(jpeg_output_extent_capacity(128, 64, 256, 256, 320) == 128);
    assert(jpeg_output_extent_capacity(256, 64, 256, 256, 320) == 0);
    return 0;
}
