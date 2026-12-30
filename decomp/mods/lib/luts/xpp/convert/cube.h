#ifndef FM_LUT_CUBE_H
#define FM_LUT_CUBE_H

#include <stddef.h>

enum FM_LutCubeError {
    FM_LUT_CUBE_OK, FM_LUT_CUBE_1D, FM_LUT_CUBE_DOMAIN,
    FM_LUT_CUBE_SIZE, FM_LUT_CUBE_DATA, FM_LUT_CUBE_CALLBACK
};

enum FM_LutCubeRowResult { FM_LUT_CUBE_STOP, FM_LUT_CUBE_NEXT, FM_LUT_CUBE_PAUSE };

/* The ordinal is zero based, red varies fastest, and rgb belongs to the call.
 * The bounded feed can stop after accepting a row. Pass NULL to validate
 * without a sink. */
typedef int (*FM_LutCubeRow)(void *, unsigned edge, unsigned ordinal, const float rgb[3]);

struct FM_LutCube {
    unsigned edge, rows;
    char title[28];
    char line[256];
    unsigned used, space;
    unsigned first : 1, comment : 1, overflow : 1, title_line : 1;
    enum FM_LutCubeError error;
};

void FM_LutCube_init(struct FM_LutCube *cube);
enum FM_LutCubeError FM_LutCube_feed(struct FM_LutCube *cube, const char *data,
                                    size_t length, FM_LutCubeRow row, void *context);
/* Resume with the unread suffix after PAUSE, which stops at the row ending. */
enum FM_LutCubeError FM_LutCube_feed_bounded(struct FM_LutCube *cube, const char *data,
                                            size_t length, size_t *consumed,
                                            FM_LutCubeRow row, void *context);
enum FM_LutCubeError FM_LutCube_finish(struct FM_LutCube *cube, FM_LutCubeRow row, void *context);

#endif
