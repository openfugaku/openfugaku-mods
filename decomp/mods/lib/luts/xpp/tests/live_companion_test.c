#include <assert.h>
#include <stddef.h>

#include "fm_lut_live_companion.h"
#include "x70_checksum.h"

static struct FM_LutLiveCompanion file;
static const unsigned int recipe_crc = 0x7aff6bc6;

static void seal(void)
{
    file.body_crc = x70_crc32((const unsigned char *)&file + offsetof(struct FM_LutLiveCompanion, base),
                             sizeof file.base + sizeof file.nodes);
}

static int valid(void)
{
    return FM_LutLiveCompanion_valid(&file, sizeof file, recipe_crc);
}

int main(void)
{
    file.magic = 0x314e564c;
    file.recipe_crc = recipe_crc;
    file.node_count = FM_LUT_LIVE_NODES;
    file.base.matrix[0] = -4096;
    file.base.matrix[4] = 4095;
    for (unsigned int ch = 0; ch < 3; ++ch)
        file.base.points[ch][27] = 16383;
    file.nodes[FM_LUT_LIVE_NODES - 1] = 0x80200010;
    seal();
    assert(valid());
    assert(!FM_LutLiveCompanion_valid(&file, sizeof file - 1, recipe_crc));
    assert(!FM_LutLiveCompanion_valid(&file, sizeof file + 1, recipe_crc));
    assert(!FM_LutLiveCompanion_valid(&file, sizeof file, recipe_crc ^ 1));

    --file.node_count;
    assert(!valid());
    ++file.node_count;
    file.magic ^= 1;
    assert(!valid());
    file.magic ^= 1;
    file.nodes[FM_LUT_LIVE_NODES - 1] ^= 1;
    assert(!valid());
    seal();
    assert(valid());

    static const unsigned int bad_nodes[] = {2041u, 1021u << 11, 2041u << 21};
    for (unsigned int i = 0; i < sizeof bad_nodes / sizeof bad_nodes[0]; ++i) {
        file.nodes[0] = bad_nodes[i];
        seal();
        assert(!valid());
    }
    file.nodes[0] = 2040u | (1020u << 11) | (2040u << 21);
    seal();
    assert(valid());

    file.base.padding = 1;
    seal();
    assert(!valid());
    file.base.padding = 0;
    file.base.matrix[0] = -4097;
    seal();
    assert(!valid());
    file.base.matrix[0] = 1024;
    file.base.points[0][27] = 16384;
    seal();
    assert(!valid());
    file.base.points[0][27] = 16383;
    file.base.points[1][1] = 16;
    seal();
    assert(!valid());
    return 0;
}
