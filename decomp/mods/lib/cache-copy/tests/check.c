#include "fm_cache_copy.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    unsigned char source[160], destination[160];
    unsigned int i;
    for (i = 0; i != sizeof source; ++i) source[i] = (unsigned char)(i * 7u + 3u);
    for (i = 0; i != sizeof destination; ++i) destination[i] = 0xa5;
    FM_cacheCopyLines(destination, source, 128);
    assert(!memcmp(source, destination, 128));
    assert(destination[128] == 0xa5);
    memset(destination, 0xa5, sizeof destination);
    FM_cacheCopyLines(destination, source, 4);
    assert(!memcmp(source, destination, 4));
    assert(destination[4] == 0xa5);
    FM_cacheCopyLines(destination, source, 0);
    assert(destination[4] == 0xa5);
    return 0;
}
