#include <assert.h>
#include <string.h>

#include "../arch/aarch64/plane.c"
#include "../arch/aarch64/install.c"

enum { WIDTH = 29, HEIGHT = 5, STRIDE = 128, ENCODED_WIDTH = STRIDE / 4 };
static uint16_t size[] = {WIDTH, HEIGHT};
static uint16_t lengths[HEIGHT] = {0, 5, 3, STRIDE + 2, 5};
static _Alignas(8) uint8_t rows[HEIGHT][STRIDE];
static unsigned int frames, sign_frames, installs;
static void *expected;

static int osd_install_plane(int index, const void *dimensions, void *plane,
                             uint16_t *sizes, int zero, int arg5)
{
    assert(index == 7 && dimensions == size && plane == expected);
    assert(sizes == lengths && zero == 0 && arg5 == 13);
    ++installs;
    return 42;
}

static void send(void *plane)
{
    expected = plane;
    assert(submit(7, size, plane, lengths, 0, 13) == 42);
}

static unsigned int line(void *self, unsigned int y, struct osd_rle_span *out)
{
    assert(self == rows && y < HEIGHT);
    out[0] = (struct osd_rle_span){1, 3, 0xffffffd0u};
    return 1;
}

/* A sign on the first row, two pixels wide, where the line below also
 * paints. */
static unsigned int sign_line(void *self, unsigned int y, struct osd_rle_span *out)
{
    assert(self == rows && y < HEIGHT);
    out[0] = (struct osd_rle_span){2, 4, 0x112233ffu};
    return y == 0;
}

/* Signs are published first, with the frame the overlay's painters get. */
static const struct FM_ScreenShootingOverlay *signs_frame;
static void paint_signs(const struct FM_ScreenShootingSigns *signs)
{
    assert(++sign_frames == 1 && frames == 0);
    signs_frame = signs->frame;
    signs->frame->paint(signs->frame->surface, sign_line, rows, 1);
}
FM_ON(FM_ScreenShootingSigns, paint_signs);

static void paint_frame(const struct FM_ScreenShootingOverlay *frame)
{
    assert(++frames == 1 && sign_frames == 1 && frame == signs_frame);
    assert(frame->width == WIDTH && frame->height == HEIGHT);
    send(rows); /* A nested conversion still forwards stock exactly once. */
    frame->paint(frame->surface, line, rows, 1);
}
FM_ON(FM_ScreenShootingOverlay, paint_frame);

static unsigned int colored(void *self, unsigned int y, struct osd_rle_span *out)
{
    (void)self;
    out[0] = (struct osd_rle_span){1, 3, 0x11223344u};
    out[1] = (struct osd_rle_span){WIDTH - 1, WIDTH + 5, 0xaabbccddu};
    return y == 0 ? 2 : 0;
}

static void check_linear(void)
{
    /* The same span as a memory word: the RLE byte order, or B, G, R, A. */
    const uint32_t clear = SCREEN_XP5_OSD_LINEAR_ABGR ? 0x01000000u : 0x00000001u;
    const uint32_t held = SCREEN_XP5_OSD_LINEAR_ABGR ? 0x00000001u : 0x01000000u;
    const uint32_t first = SCREEN_XP5_OSD_LINEAR_ABGR ? 0x11223344u : 0x44112233u;
    const uint32_t last = SCREEN_XP5_OSD_LINEAR_ABGR ? 0xaabbccddu : 0xddaabbccu;
    uint32_t pixels[HEIGHT + 1][STRIDE / 4] = {{0}};
    pixels[0][1] = held;        /* the lowest alpha still counts as drawn */
    pixels[0][2] = clear;       /* color without alpha does not */
    struct surface surface = {(uint8_t *)pixels, NULL, WIDTH, HEIGHT, STRIDE};
    paint_linear(&surface, colored, NULL, 1);
    assert(pixels[0][1] == held && pixels[0][2] == first);
    assert(pixels[0][WIDTH - 1] == last && !pixels[0][WIDTH]);
    assert(!pixels[1][1] && !pixels[HEIGHT][1]);
    paint_linear(&surface, colored, NULL, 0);
    assert(pixels[0][1] == first);
}

static void check_padded_encoded(void)
{
    uint16_t padded_lengths[HEIGHT] = {5, 0, 0, 0, 0};
    _Alignas(8) uint8_t padded_rows[HEIGHT][STRIDE];
    memset(padded_rows, 0, sizeof padded_rows);
    padded_rows[0][4] = ENCODED_WIDTH - 1;
    struct surface surface = {(uint8_t *)padded_rows, padded_lengths, WIDTH, HEIGHT, STRIDE};
    paint_encoded(&surface, colored, NULL, 1);
    const uint8_t expected[] = {
        0, 0, 0, 0, 0,
        0x44, 0x33, 0x22, 0x11, 1,
        0, 0, 0, 0, WIDTH - 5,
        0xdd, 0xcc, 0xbb, 0xaa, 0,
        0, 0, 0, 0, ENCODED_WIDTH - WIDTH - 1,
    };
    assert(padded_lengths[0] == sizeof expected);
    assert(!memcmp(padded_rows[0], expected, sizeof expected));
}

int main(void)
{
    check_linear();
    check_padded_encoded();
    memset(rows, 0xaa, sizeof rows);
    rows[1][4] = ENCODED_WIDTH - 1;  /* opaque stock row covering padded width */
    rows[4][4] = ENCODED_WIDTH;      /* malformed coverage */
    osd_ui_mode = 4;
    assert(!FM_Screen_shootingShown());
    send(rows);
    osd_ui_mode = REC;
    osd_menu_active = 1;
    assert(!FM_Screen_shootingShown());
    send(rows);
    osd_menu_active = 0;
    assert(FM_Screen_shootingShown());
    send(rows[0] + 1);
    send(0);
    size[0] = 0;
    send(rows);
    size[0] = WIDTH;
    assert(frames == 0 && sign_frames == 0 && installs == 5);
    send(rows);
    /* The first row looks empty even when the rest is a different
     * format. No callback or partial rewrite of this frame is allowed. */
    assert(frames == 0 && sign_frames == 0 && installs == 6 && lengths[0] == 0 && rows[0][0] == 0xaa);
    lengths[2] = 5;
    send(rows);
    assert(frames == 0 && sign_frames == 0 && installs == 7 && lengths[0] == 0);
    lengths[3] = 5;
    send(rows);
    assert(frames == 1 && sign_frames == 1 && installs == 9);
    /* The sign was on the plane first: the line, painted under, has only
     * the pixel the sign left. */
    const uint8_t painted[] = {0,0,0,0,0, 0xd0,255,255,255,0, 0xff,0x33,0x22,0x11,1,
                               0,0,0,0,ENCODED_WIDTH-5, 0,0,0,0};
    assert(lengths[0] == 20 && !memcmp(rows[0], painted, sizeof painted));
    assert(rows[0][24] == 0xaa && lengths[1] == 5 && rows[1][0] == 0xaa);
    assert(lengths[2] == 5 && lengths[3] == 5 && lengths[4] == 5);
    assert(rows[2][0] == 0xaa && rows[3][0] == 0xaa && rows[4][0] == 0xaa);
    return 0;
}
