#include <assert.h>
#include "fm_playback_assignments.h"

int main(void)
{
    for (unsigned int key = 0; key <= UINT8_MAX; ++key) {
        assert(FM_PlaybackButtons_stockKey(key) == (key == 0 || key == 4 || key == 5));
        assert(FM_PlaybackButtons_customKey(key) == (key == 8 || key == 9 || key == 10));
    }
    return 0;
}
