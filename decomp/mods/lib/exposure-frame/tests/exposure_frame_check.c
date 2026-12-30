#include <stdio.h>

#include "fm_exposure_frame.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

int main(void)
{
    CHECK(FM_exposure_frame_share(0, 100, 0, 100) == 256);
    CHECK(FM_exposure_frame_share(0, 100, 25, 75) == 128);
    CHECK(FM_exposure_frame_share(0, 100, 200, 300) == 0);
    CHECK(FM_exposure_frame_share(40, 60, 0, 50) == 128);
    CHECK(FM_exposure_frame_share(0, 3, 1, 3) == 171);   /* 2/3, rounded */
    CHECK(FM_exposure_frame_share(10, 20, 10, 20) == 256);
    puts("ok");
    return 0;
}
