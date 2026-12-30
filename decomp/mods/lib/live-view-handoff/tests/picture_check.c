/* FM_XppLiveView_picture: full and cropped slots, and the descriptors it refuses. */
#include <stdio.h>
#include <string.h>

#include "xpp_live_view_handoff.h"

static int failed;

static struct FM_XppLiveViewFrame slot(unsigned int width, unsigned int rows, unsigned int window_rows,
                                       unsigned int window_width)
{
    struct FM_XppLiveViewFrame f;
    memset(&f, 0, sizeof f);
    f.address = 0x03000000u;
    f.kind = f.stride = width;
    f.extent = rows;
    f.width = window_rows;
    f.height = window_width;
    return f;
}

static void expect(const char *name, struct FM_XppLiveViewFrame f, int taken, unsigned int top, unsigned int bottom,
                   unsigned int left, unsigned int right)
{
    struct FM_XppLiveViewPicture p;
    int got;
    memset(&p, 0, sizeof p);
    got = FM_XppLiveView_picture(&f, &p);
    if (got != taken || (taken && (p.slot_width != f.kind || p.slot_rows != (f.extent & ~1u) || p.top != top ||
                                   p.bottom != bottom || p.left != left || p.right != right))) {
        printf("%s: got %d, rows %u..%u, columns %u..%u\n", name, got, p.top, p.bottom, p.left, p.right);
        failed = 1;
    }
}

int main(void)
{
    struct FM_XppLiveViewFrame f = slot(720, 480, 480, 720);
    expect("LCD 3:2", f, 1, 0, 480, 0, 720);
    f.horizontal = 37u | 38u << 16;
    expect("LCD 16:9 in a full slot", f, 1, 37, 442, 0, 720);
    f = slot(720, 405, 480, 720);
    f.horizontal = 37u | 38u << 16;
    expect("LCD 16:9 in its own slot", f, 1, 0, 404, 0, 720);
    f = slot(720, 480, 480, 720);
    f.vertical = 120u | 120u << 16;
    expect("LCD 1:1 in a full slot", f, 1, 0, 480, 120, 600);
    f.vertical = 121u | 121u << 16;
    expect("odd columns round inwards", f, 1, 0, 480, 122, 598);
    f = slot(720, 480, 480, 960);
    f.vertical = 120u | 120u << 16;
    expect("columns outside the slot", f, 1, 0, 480, 0, 720);
    f = slot(1024, 682, 682, 1024);
    f.horizontal = 53u | 53u << 16;
    expect("EVF 16:9", f, 1, 53, 629, 0, 1024);

    f = slot(640, 480, 480, 640);
    expect("another width", f, 0, 0, 0, 0, 0);
    f = slot(720, 480, 480, 720);
    f.stride = 768;
    expect("another stride", f, 0, 0, 0, 0, 0);
    f = slot(720, 480, 480, 720);
    f.offset = 2;
    expect("a moved source", f, 0, 0, 0, 0, 0);
    f = slot(720, 480, 480, 720);
    f.address += 32;
    expect("an unaligned address", f, 0, 0, 0, 0, 0);
    f = slot(720, 400, 480, 720);
    expect("rows that fit neither form", f, 0, 0, 0, 0, 0);
    f = slot(720, 480, 480, 720);
    f.vertical = 200u | 200u << 16;
    expect("more than half hidden", f, 0, 0, 0, 0, 0);
    return failed;
}
