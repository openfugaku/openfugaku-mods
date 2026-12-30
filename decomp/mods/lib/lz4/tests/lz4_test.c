#include "lz4.h"

#include <assert.h>
#include <string.h>

static char plain[4096];
static char packed[8192];
static char back[sizeof plain + 8];

int main(void)
{
    for (unsigned int i = 0; i < sizeof plain; ++i)
        plain[i] = (char)("fujimod-lz4-block-"[i % 18] + (int)(i / 512));

    int size = LZ4_compress_default(plain, packed, (int)sizeof plain, (int)sizeof packed);
    assert(size > 0 && size < (int)sizeof plain);
    assert(strcmp(LZ4_versionString(), LZ4_VERSION_STRING) == 0);

    assert(LZ4_decompress_safe(packed, back, size, (int)sizeof plain) == (int)sizeof plain);
    assert(memcmp(back, plain, sizeof plain) == 0);

    /* The decoder writes no more than the declared capacity. */
    memset(back, 0x55, sizeof back);
    assert(LZ4_decompress_safe(packed, back, size, 64) < 0);
    assert(back[64] == 0x55);

    /* Truncated input fails instead of reading past the block. */
    assert(LZ4_decompress_safe(packed, back, size - 1, (int)sizeof plain) < 0);
    return 0;
}
