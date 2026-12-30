#include <assert.h>
#include "fm_linear_osd.h"

int main(void)
{
    uint8_t header[32] = {'X', '6', 'O', 'S', 'D', 0, 1, 0, 32, 0, 6, 0, 128, 0, 0, 0,
                          0, 3, 0, 0, 4, 0, 0, 0, 1};
    struct FM_LinearOSD info;
    uint64_t address = (1ull << 32) + 4;
    assert(FM_LinearOSD_decode(header, address, &info));
    assert(info.width == 32 && info.height == 6 && info.stride == 128);
    for (unsigned int i = 0; i < sizeof header; ++i) {
        header[i] ^= 1;
        assert(!FM_LinearOSD_decode(header, address, &info));
        header[i] ^= 1;
    }
    assert(!FM_LinearOSD_decode(header, address + 4, &info));
    header[20] = 5;
    assert(!FM_LinearOSD_decode(header, address + 1, &info));
    header[20] = 0;
    header[24] = 0;
    assert(!FM_LinearOSD_decode(header, 0, &info));
    header[20] = 0xfc;
    header[21] = header[22] = header[23] = 0xff;
    header[24] = 7;
    assert(!FM_LinearOSD_decode(header, (1ull << 35) - 4, &info));
    header[24] = header[25] = header[26] = header[27] = 0xff;
    assert(!FM_LinearOSD_decode(header, UINT64_MAX - 3, &info));
    return 0;
}
