#include <stdio.h>

#include "fm_playback_decode.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)
#define WORKSPACE (0x0c8ff800u - 0x0a172800u)

int main(void)
{
    CHECK(FM_playback_decode_shift(4896, 3264, WORKSPACE) == 0);
    CHECK(FM_playback_decode_shift(9792, 3264, WORKSPACE) == 1);
    CHECK(FM_playback_decode_shift(9793, 3264, WORKSPACE) == 0);
    CHECK(FM_playback_decode_shift(9792, 3265, WORKSPACE) == 0);
    CHECK(FM_playback_decode_shift(16385, 3264, WORKSPACE) == 0);
    CHECK(FM_playback_decode_shift(9792, 3264, 0x7fffffffu) == 0);
    puts("ok");
    return 0;
}
