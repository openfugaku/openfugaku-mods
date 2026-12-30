#include <stddef.h>

#include "../include/fm_lut_live_companion.h"
#include "fm_card_film_lut.h"
#include "x70_checksum.h"

_Static_assert(sizeof(struct FM_LutLiveBase) == 188, "LVN1 neutral base layout");
_Static_assert(offsetof(struct FM_LutLiveCompanion, nodes) == 204, "LVN1 node offset");
_Static_assert(sizeof(struct FM_LutLiveCompanion) == 19856, "LVN1 bounded file size");
_Static_assert(FM_CARD_FILM_LUT_NODES == FM_LUT_LIVE_NODES, "Shared packed LUT nodes");

int FM_LutLiveCompanion_valid(const struct FM_LutLiveCompanion *file, unsigned int size,
                              unsigned int recipe_crc)
{
    if (size != sizeof *file || file->magic != 0x314e564cu ||
        file->recipe_crc != recipe_crc || file->node_count != FM_LUT_LIVE_NODES ||
        file->base.padding ||
        x70_crc32((const unsigned char *)file + offsetof(struct FM_LutLiveCompanion, base),
                  sizeof file->base + sizeof file->nodes) != file->body_crc)
        return 0;
    for (unsigned int i = 0; i < 9; ++i)
        if (file->base.matrix[i] < -4096 || file->base.matrix[i] > 4095) return 0;
    for (unsigned int ch = 0; ch < 3; ++ch) {
        const unsigned short *points = file->base.points[ch];
        if (points[27] > 16383) return 0;
        for (unsigned int i = 1; i < 28; ++i)
            if (points[i] < points[i - 1]) return 0;
    }
    return FM_FilmLutNodesValid(file->nodes);
}
