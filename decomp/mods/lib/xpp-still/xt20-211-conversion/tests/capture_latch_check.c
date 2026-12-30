#include "../capture_latch.h"
#include <assert.h>

int main(void)
{
    struct FM_CaptureMarks marks = {0};
    unsigned char a[1], b[1], other[9];

    /* Two photos in one reused record: each is new once, at its first metadata write. */
    for (int photo = 0; photo < 2; ++photo) {
        FM_CaptureMarks_developed(&marks, a);
        assert(FM_CaptureMarks_take(&marks, a));
        assert(!FM_CaptureMarks_take(&marks, a));       /* the JPEG after the RAF */
    }
    /* The next frame develops before the preceding one is encoded. */
    FM_CaptureMarks_developed(&marks, a);
    FM_CaptureMarks_developed(&marks, b);
    assert(FM_CaptureMarks_take(&marks, a) && FM_CaptureMarks_take(&marks, b));
    assert(!FM_CaptureMarks_take(&marks, a) && !FM_CaptureMarks_take(&marks, b));
    /* A second build of one frame is one photo. */
    FM_CaptureMarks_developed(&marks, a);
    FM_CaptureMarks_developed(&marks, a);
    assert(FM_CaptureMarks_take(&marks, a) && !FM_CaptureMarks_take(&marks, a));
    /* Frames that never wrote metadata do not shut out a new one. */
    for (int i = 0; i < 9; ++i) FM_CaptureMarks_developed(&marks, &other[i]);
    assert(FM_CaptureMarks_take(&marks, &other[8]));
    FM_CaptureMarks_developed(&marks, 0);
    assert(!FM_CaptureMarks_take(&marks, 0));
    return 0;
}
