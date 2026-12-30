#include <assert.h>
#include "../exr2/preview_retry.h"

int main(void)
{
    int attempts = FM_PREVIEW_EXTENDED_ATTEMPTS;
    for (unsigned int i = 1; i <= 8; ++i)
        assert(FM_PreviewRetryScale(&attempts, i, 130) == 0);
    assert(FM_PreviewRetryScale(&attempts, 9, 540) == 1536);
    assert(attempts == 15);
    assert(FM_PreviewRetryScale(&attempts, 10, 1830) == 4096);
    assert(attempts == 10);

    /* Ordinary stock requests and negative target-size searches stay intact. */
    for (int n = -15; n < 15; ++n) {
        attempts = n;
        assert(FM_PreviewRetryScale(&attempts, 9, 540) == 0);
        assert(FM_PreviewRetryScale(&attempts, 10, 647) == 0);
        assert(attempts == n);
    }
    attempts = 15;
    assert(FM_PreviewRetryScale(&attempts, 11, 700) == 0);
    assert(FM_PreviewRetryScale(&attempts, 9, 2048) == 2048);
    assert(FM_PreviewRetryScale(&attempts, 10, 5000) == 5000);
    assert(attempts == 10);
    return 0;
}
