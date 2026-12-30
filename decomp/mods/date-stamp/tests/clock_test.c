#include <assert.h>
#include "../arch/aarch64/clock.h"

int main(void)
{
    struct stamp_clock out;
    FM_StampReference base = {{0, 2, 28, 23, 59, 59}, 100, 9800000};
    assert(!FM_StampAt(&base, 99, &out));
    assert(FM_StampAt(&base, 99 + base.hz, &out));
    assert(out.day == 28 && out.hour == 23 && out.minute == 59);
    assert(FM_StampAt(&base, 100 + base.hz, &out));
    assert(out.month == 2 && out.day == 29 && !out.hour && !out.minute);
    base.civil[0] = 25;
    assert(FM_StampAt(&base, 100 + base.hz, &out));
    assert(out.month == 3 && out.day == 1);
    base.civil[2] = 29;
    assert(!FM_StampAt(&base, 100, &out));
    base = (FM_StampReference){{24, 12, 31, 23, 59, 0}, 10, 1000000000};
    assert(FM_StampAt(&base, 60000000010ULL, &out));
    assert(out.year == 25 && out.month == 1 && out.day == 1 && !out.hour && !out.minute);
    base.civil[0] = 99;
    assert(!FM_StampAt(&base, 60000000010ULL, &out));
    base.hz = 0;
    assert(!FM_StampAt(&base, 10, &out));
    return 0;
}
