/* The painted report screen against the picture the cached one drew: every
 * pixel of a 720 x 480 frame is compared with the per-pixel rules the old
 * rasters used (draw_text, draw_brand, draw_progress and draw_qr of ui.c
 * before the painters), over stock's black screen and white QR ground. */
#include "paint.h"
#include "fm_qr_grid.h"
#include "x70_qrcode.h"
#include "generated/font.h"
#include "generated/brand.h"

#include <assert.h>
#include <string.h>

enum { W = REPORT_SCREEN_WIDTH, H = REPORT_SCREEN_HEIGHT, PITCH = W + 8, GUARD = 4, ROWS = H + 2 * GUARD };
static unsigned int painted[ROWS * PITCH], expected[H][W];
static const unsigned int WHITE = 0xffffffffu, BLACK = 0x000000ffu, TRACK = 0x303030ffu, PAD = 0x5a5a5a5au;
static uint8_t qr[qrcodegen_BUFFER_LEN_MAX], scratch[qrcodegen_BUFFER_LEN_MAX];

/* Stock's part of the frame: black, with the white ground under a QR. */
static struct FM_OsdSurface ground(int with_qr)
{
    int x, y;
    for (x = 0; x < ROWS * PITCH; x++) painted[x] = PAD;
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            painted[(y + GUARD) * PITCH + x] = expected[y][x] = with_qr && x >= REPORT_QR_X ? WHITE : BLACK;
    return (struct FM_OsdSurface){painted + GUARD * PITCH, W, H, PITCH};
}

static void compare(void)
{
    int x, y;
    for (y = -GUARD; y < H + GUARD; y++)
        for (x = 0; x < PITCH; x++)
            assert(painted[(y + GUARD) * PITCH + x] == (y >= 0 && y < H && x < W ? expected[y][x] : PAD));
}

/* Every character of a line the panel always shows has a glyph: a blank one
 * drops a letter from the screen and from the expectation alike. */
static void fixed_lines_have_glyphs(void)
{
    static const char *const lines[] = {"scan to", "report", "usb debug enabled", "report failed",
                                        "EXIT ends debug", "no memory card"};
    unsigned int line, row;
    const char *c;
    for (line = 0; line < sizeof lines / sizeof lines[0]; line++)
        for (c = lines[line]; *c; c++)
            if (*c != ' ') {
                unsigned int lit = 0;
                for (row = 0; row < 9; row++) lit |= report_font[*c - 32][row];
                assert(lit);
            }
}

/* text() and draw_text() of the cached panel: a raster at (20, y + 24),
 * min(strlen * 6 * scale, 220) wide and 9 * scale high. */
static void expect_text(const char *text, int y, unsigned int scale)
{
    unsigned int width = (unsigned int)strlen(text) * 6 * scale, height = 9 * scale, px, py;
    if (width > 220) width = 220;
    for (py = 0; py < height; py++)
        for (px = 0; px < width; px++) {
            unsigned int column = px / scale, cell = column / 6;
            unsigned char ch = (unsigned char)text[cell];
            expected[y + 24 + py][20 + px] = ch >= 32 && ch <= 126 && column % 6 < 5 &&
                (report_font[ch - 32][py / scale] & (1u << (4 - column % 6))) ? WHITE : BLACK;
        }
}

static void expect_brand(void)
{
    unsigned int width = (sizeof report_brand[0] - 1) * 3, height = sizeof report_brand / sizeof report_brand[0] * 3, x, y;
    for (y = 0; y < height; y++)
        for (x = 0; x < width; x++)
            expected[24 + y][20 + x] = report_brand[y / 3][x / 3] == '#' ? WHITE : BLACK;
}

static void expect_progress(unsigned int fill)
{
    unsigned int width = REPORT_PROGRESS_WIDTH + 2, height = REPORT_PROGRESS_HEIGHT, x, y;
    for (y = 0; y < height; y++)
        for (x = 0; x < width; x++)
            expected[REPORT_PROGRESS_Y + y][REPORT_PROGRESS_X + x] =
                !x || x + 1 == width || !y || y + 1 == height || x <= fill ? WHITE : TRACK;
}

static void expect_qr(const uint8_t *code)
{
    struct FM_QrGrid grid = FM_QrGrid_fit(FM_QrGrid_size(code), 480, 480, FM_QR_QUIET_MODULES);
    int x, y;
    for (y = 0; y < grid.side; y++)
        for (x = 0; x < grid.side; x++)
            expected[grid.y + y][240 + grid.x + x] =
                FM_QrGrid_dark(code, x / grid.scale, y / grid.scale) ? BLACK : WHITE;
}

static void panel(const struct report_picture *picture)
{
    struct FM_OsdSurface surface = ground(picture->qr != 0);
    expect_brand();
    expect_text(picture->build, 48, 2);
    if (picture->qr || picture->loading) {
        expect_text("scan to", 96, 3); expect_text("report", 126, 3); expect_text("usb debug enabled", 188, 2);
    } else {
        expect_text("report failed", 75, 2);
        if (picture->failure) expect_text(picture->failure, 100, 2);
    }
    if (picture->usb_hint) expect_text("EXIT ends debug", 390, 2);
    report_paint_panel(&surface, picture);
    if (picture->loading) {
        expect_progress(picture->progress_fill);
        report_paint_progress(&surface, picture->progress_fill);
    }
    if (picture->qr) {
        expect_qr(picture->qr);
        report_paint_qr(&surface, picture->qr);
    }
    compare();
}

static void encode(const char *text, int version)
{
    assert(qrcodegen_encodeText(text, scratch, qr, qrcodegen_Ecc_MEDIUM, version, version,
                                qrcodegen_Mask_0, true));
}

static void every_state_matches_the_cached_picture(void)
{
    static const unsigned int fills[] = {0, 1, 137, 319, 320};
    static char link[1200];
    unsigned int i;
    for (i = 0; i < sizeof fills / sizeof fills[0]; i++)
        panel(&(struct report_picture){.build = "0.3.1-0123456", .loading = 1, .progress_fill = fills[i]});
    panel(&(struct report_picture){.build = "0.3.1-0123456+", .loading = 1, .usb_hint = 1});
    panel(&(struct report_picture){.build = "0.3.1-0123456", .failure = "no memory card"});
    panel(&(struct report_picture){.build = "0.3.1-0123456", .failure = "ffffffed", .usb_hint = 1});
    /* A build string wider than the panel is cut at 220 pixels, mid-cell. */
    panel(&(struct report_picture){.build = "2026.12.24-0123456789abcdef-dirty~{|}", .failure = "\x01\x7f wide"});
    memset(link, 'a', sizeof link - 1);
    memcpy(link, "https://fujimod.com/report#", 27);
    link[60] = 0;
    encode(link, 5);
    panel(&(struct report_picture){.build = "0.3.1-0123456", .qr = qr, .usb_hint = 1});
    link[60] = 'a'; link[900] = 0;
    encode(link, 25);
    panel(&(struct report_picture){.build = "0.3.1-0123456", .qr = qr});
    link[900] = 'a';
    encode(link, 40);
    panel(&(struct report_picture){.build = "0.3.1-0123456", .qr = qr});
    assert(FM_QrGrid_size(qr) == 177);
}

/* A frame of any other size, or none, is not written at all. */
static void an_unknown_frame_is_untouched(void)
{
    static const struct { unsigned int width, height, pitch; } sizes[] = {
        {640, 480, 640}, {720, 479, 720}, {1280, 720, 1280}, {0, 0, 0}, {720, 480, 700}};
    const struct report_picture picture = {.build = "0.3.1", .loading = 1, .usb_hint = 1, .progress_fill = 9};
    unsigned int i, word;
    encode("https://fujimod.com/report#x", 3);
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        struct FM_OsdSurface surface = {painted, sizes[i].width, sizes[i].height, sizes[i].pitch};
        for (word = 0; word < ROWS * PITCH; word++) painted[word] = PAD;
        assert(!report_paint_knows(&surface));
        report_paint_panel(&surface, &picture);
        report_paint_progress(&surface, 9);
        report_paint_qr(&surface, qr);
        for (word = 0; word < ROWS * PITCH; word++) assert(painted[word] == PAD);
    }
    {
        struct FM_OsdSurface surface = ground(0);
        assert(report_paint_knows(&surface));
        report_paint_qr(&surface, 0);
        report_paint_progress(&surface, 0xffffffffu);
        expect_progress(320);
        compare();
    }
}

/* A larger frame is painted in its top-left 720 x 480, as the rear screen
 * is, and nowhere else; a smaller one has no window. */
static void a_larger_frame_is_painted_in_its_corner(void)
{
    enum { W = 1024, H = 768, P = 1032 };
    static unsigned int large[H * P];
    const struct report_picture picture = {.build = "0.3.1", .usb_hint = 1};
    struct FM_OsdSurface frame = {large, W, H, P}, window, small = {large, 719, 480, P};
    unsigned int x, y;
    encode("https://fujimod.com/report#x", 5);
    for (y = 0; y < H; y++)
        for (x = 0; x < P; x++) large[y * P + x] = y < REPORT_SCREEN_HEIGHT && x >= REPORT_QR_X && x < REPORT_SCREEN_WIDTH ? WHITE : y < REPORT_SCREEN_HEIGHT && x < REPORT_QR_X ? BLACK : PAD;
    assert(!report_paint_window(&small, &window));
    assert(report_paint_window(&frame, &window));
    assert(window.pixels == large && window.width == 720 && window.height == 480 && window.pitch == P);
    report_paint_panel(&window, &picture);
    report_paint_qr(&window, qr);
    {
        struct FM_OsdSurface same = ground(1);
        report_paint_panel(&same, &picture);
        report_paint_qr(&same, qr);
        for (y = 0; y < H; y++)
            for (x = 0; x < P; x++)
                assert(large[y * P + x] == (x < 720 && y < 480 ? same.pixels[y * same.pitch + x] : PAD));
    }
}

int main(void)
{
    fixed_lines_have_glyphs();
    every_state_matches_the_cached_picture();
    an_unknown_frame_is_untouched();
    a_larger_frame_is_painted_in_its_corner();
    return 0;
}
