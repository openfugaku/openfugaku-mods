#ifndef FM_LUT_LIVE_COMPANION_H
#define FM_LUT_LIVE_COMPANION_H

enum { FM_LUT_LIVE_NODES = 17 * 17 * 17 };

struct FM_LutLiveBase {
    short matrix[9];
    unsigned short points[3][28];
    unsigned short padding;
};

/* LVN1 is little-endian. Both the XPP adapter and the host reader use the
 * naturally aligned wire layout so Cardio can read directly into a bank. */
struct FM_LutLiveCompanion {
    unsigned int magic, recipe_crc, body_crc, node_count;
    struct FM_LutLiveBase base;
    unsigned int nodes[FM_LUT_LIVE_NODES];
};

int FM_LutLiveCompanion_valid(const struct FM_LutLiveCompanion *, unsigned int size,
                              unsigned int recipe_crc);

#endif
