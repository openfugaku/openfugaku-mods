#include "fm_jpeg_canvas.h"
#include "media/metadata_tables.h"
#include <assert.h>

const struct metadata_mode metadata_modes[40] = {
    {4896, 3264, 1, 5, {0}},
    {3072, 2048, 1, 4, {0}},
    {1536, 1024, 1, 3, {0}},
    {1280, 720, 1, 2, {0}},
    {0, 0, 0, 9, {0}}
};

unsigned char metadata_find_quality_profile_index(unsigned int width, unsigned int height, int format);

int main(void)
{
    assert(metadata_find_quality_profile_index(1280, 720, 1) == 2);
    assert(metadata_find_quality_profile_index(1200, 700, 1) == 3);
    assert(metadata_find_quality_profile_index(2048, 1800, 1) == 4);
    assert(metadata_find_quality_profile_index(5200, 3500, 1) == 9);
    FM_StillJpeg_noteCanvas(5200, 3500);
    assert(metadata_find_quality_profile_index(5200, 3500, 1) == 5);
    assert(metadata_find_quality_profile_index(5200, 3500, 2) == 9);
    FM_StillJpeg_noteCanvas(1280, 720);
    assert(metadata_find_quality_profile_index(1280, 720, 1) == 2);
    assert(metadata_find_quality_profile_index(5200, 3500, 1) == 9);
    return 0;
}
