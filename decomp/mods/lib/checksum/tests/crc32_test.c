#include "x70_checksum.h"

#include <assert.h>

int main(void)
{
    const char sample[] = "123456789";
    assert(x70_crc32(sample, 0) == 0);
    assert(x70_crc32(sample, 9) == 0xcbf43926u);
    unsigned int prefix = x70_crc32(sample, 4);
    assert(x70_crc32_update(prefix, sample + 4, 0) == prefix);
    assert(x70_crc32_update(prefix, sample + 4, 5) == 0xcbf43926u);

    struct FM_Crc32Table table;
    FM_Crc32_prepare(&table);
    assert(FM_Crc32_updatePrepared(&table, 0, sample, 9) == 0xcbf43926u);
    assert(FM_Crc32_updateCpu(0, sample, 9) == 0xcbf43926u);
    assert(FM_Crc32_updatePrepared(&table, prefix, 0, 0) == prefix);

    unsigned char data[268];
    for (unsigned int i = 0; i < sizeof data; ++i)
        data[i] = (unsigned char)(i * 113u + i / 13u);
    for (unsigned int offset = 0; offset < 4; ++offset) {
        const unsigned char *start = data + offset;
        for (unsigned int split = 0; split <= 261; ++split) {
            unsigned int partial = FM_Crc32_updatePrepared(&table, prefix, start, split);
            assert(partial == x70_crc32_update(prefix, start, split));
            assert(FM_Crc32_updatePrepared(&table, partial, start + split, 261 - split) ==
                   x70_crc32_update(prefix, start, 261));
        }
    }
    return 0;
}
