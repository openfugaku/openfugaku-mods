#include <assert.h>
#define XPP_STILL_SOURCE_WINDOWS 0x1000u, 0x2000u, 0x3000u, 0x3800u
#define XPP_STILL_STRIDE_WINDOWS 0x8000u, 0x9000u, 96u
#include "xpp_still_windows.h"

int main(void)
{
    /* windows {0x1000,0x2000} and {0x3000,0x3800}; two windows with a gap between them; planes are stride 100 bytes, 10 rows = 1000 bytes */
    assert(xpp_still_in_windows(0x1000, 100, 10));          /* at the start of the first window */
    assert(xpp_still_in_windows(0x1000 + 24, 100, 10));     /* well inside it */
    assert(xpp_still_in_windows(0x2000 - 1000, 100, 10));   /* ends exactly at the window's end */
    assert(!xpp_still_in_windows(0x2000 - 999, 100, 10));   /* straddles the end by one byte */
    assert(!xpp_still_in_windows(0x1000 - 4, 100, 10));     /* starts before the window */
    assert(!xpp_still_in_windows(0x2400, 100, 10));         /* in the gap */
    assert(!xpp_still_in_windows(0x3800 - 500, 100, 10));   /* spans the end of the second window */
    assert(xpp_still_in_windows(0x3000, 100, 10));          /* second window */
    assert(!xpp_still_in_windows(0x4000, 100, 10));         /* above all windows */
    assert(!xpp_still_in_windows(0x3000, 300, 10));         /* longer than the second window (3000 > 2048) */
    assert(xpp_still_in_windows(0x8000, 96, 10));           /* the window for one row length: that length */
    assert(!xpp_still_in_windows(0x8000, 100, 10));         /* another length */
    assert(!xpp_still_in_windows(0x7ffc, 96, 10));          /* before it */
    assert(xpp_still_in_windows(0x9000 - 960, 96, 10));     /* to its end */
    assert(!xpp_still_in_windows(0x9000 - 956, 96, 10));    /* over its end */
    return 0;
}
