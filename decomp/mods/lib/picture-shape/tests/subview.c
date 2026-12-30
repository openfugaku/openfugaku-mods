#include <assert.h>
#include "fm_still_frame.h"

static bool crop(const FM_StillXP5Frame *parent, FM_StillXP5Frame *out)
{
    return FM_StillXP5Subview(parent, 1920, 1860, 3888, 1432, out);
}

int main(void)
{
    const FM_StillXP5Frame frame = {
        .plane = 0x10000000, .width_bytes = 15456, .height = 5152,
        .stride = 15744, .bytes = 5152 * 15744, .flags = 0x03100402,
    };
    FM_StillXP5Frame out;
    assert(crop(&frame, &out));
    unsigned offset = 1860 * frame.stride + 1920 * 2;
    assert(out.plane == frame.plane + offset && out.bytes == frame.bytes - offset);
    assert(out.width_bytes == 7776 && out.height == 1432 && out.stride == frame.stride);
    FM_StillXP5Frame bad = frame;
    bad.plane = 0;
    assert(!crop(&bad, &out));
    bad.plane = 0xffff0000;
    assert(!crop(&bad, &out));
    bad = frame;
    bad.stride = 15360;
    assert(!crop(&bad, &out));
    bad = frame;
    bad.second_plane = frame.plane;
    assert(!crop(&bad, &out));
    bad = frame;
    bad.flags ^= 1;
    assert(!crop(&bad, &out));
    bad = frame;
    bad.secondary_selector = 1;
    assert(!crop(&bad, &out));
    assert(out.plane == frame.plane + offset && out.bytes == frame.bytes - offset);
}
