#include <assert.h>

#include "geometry.h"

static void expect_rect(struct FM_FrameRect actual, int x, int y, int width, int height)
{
    assert(actual.x == x && actual.y == y && actual.width == width && actual.height == height);
}

struct Piece {
    int x, y;
    struct FM_FrameRect clip;
};

struct Record {
    unsigned int count;
    struct Piece pieces[32];
};

static void record_piece(void *context, int x, int y, struct FM_FrameRect clip)
{
    struct Record *record = context;
    assert(record->count < sizeof record->pieces / sizeof record->pieces[0]);
    record->pieces[record->count++] = (struct Piece){x, y, clip};
}

static void expect_piece(struct Piece piece, int x, int y, int clipX, int clipY,
                         int clipWidth, int clipHeight)
{
    assert(piece.x == x && piece.y == y);
    expect_rect(piece.clip, clipX, clipY, clipWidth, clipHeight);
}

static void canvas_and_edges(void)
{
    struct FM_FrameRect frame, edges[4];
    assert(FM_BrightFrame_clip(0, 0, 720, 480, FM_BrightFrame_canvasWidth(0), 0, &frame));
    expect_rect(frame, 0, 0, 720, 480);
    assert(FM_BrightFrame_edges(frame, edges));
    expect_rect(edges[0], 0, 0, 720, 2);
    expect_rect(edges[1], 0, 478, 720, 2);
    expect_rect(edges[2], 0, 2, 2, 476);
    expect_rect(edges[3], 718, 2, 2, 476);
    assert(FM_BrightFrame_clip(630, 470, 80, 80, FM_BrightFrame_canvasWidth(1), 0, &frame));
    expect_rect(frame, 629, 469, 11, 11);
    assert(FM_BrightFrame_clip(630, 470, 80, 80, FM_BrightFrame_canvasWidth(1), 1, &frame));
    expect_rect(frame, 630, 470, 10, 10);
    assert(FM_BrightFrame_clip(10, 20, 30, 40, 720, 0, &frame));
    expect_rect(frame, 9, 19, 32, 42);
    assert(!FM_BrightFrame_clip(10, 20, 3, 40, 720, 0, &frame));
    assert(!FM_BrightFrame_clip(650, 20, 30, 40, 640, 1, &frame));
    assert(!FM_BrightFrame_edges((struct FM_FrameRect){0, 0, 4, 8}, edges));
}

static void classic_corners_and_bars(void)
{
    static const int sizes[][2] = {{455, 304}, {324, 216}, {620, 413}, {644, 430}};
    for (unsigned int i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        int width = sizes[i][0], height = sizes[i][1];
        struct Record record = {0};
        FM_BrightFrame_corners((struct FM_FrameRect){10, 20, width, height}, width, height,
                               record_piece, &record);
        assert(record.count == 4);
        expect_piece(record.pieces[0], 10, 20, 10, 20, (width - 60) / 2, (height - 60) / 2);
        expect_piece(record.pieces[3], 10, 20, 10 + (width + 61) / 2, 20 + (height + 61) / 2,
                     (width - 60) / 2, (height - 60) / 2);
    }

    struct Record record = {0};
    FM_BrightFrame_corners((struct FM_FrameRect){0, 0, 720, 480}, 324, 216, record_piece, &record);
    assert(record.count == 24);
    expect_piece(record.pieces[0], 0, 0, 0, 0, 132, 78);
    expect_piece(record.pieces[1], 101, 0, 132, 0, 101, 7);
    expect_piece(record.pieces[2], 202, 0, 233, 0, 97, 7);
    expect_piece(record.pieces[3], 0, 47, 0, 78, 7, 47);
    expect_piece(record.pieces[5], 0, 141, 0, 172, 7, 38);
    expect_piece(record.pieces[23], 396, 333, 713, 364, 7, 38);

    record.count = 0;
    FM_BrightFrame_corners((struct FM_FrameRect){0, 0, 60, 480}, 324, 216, record_piece, &record);
    assert(record.count == 0);
    FM_BrightFrame_corners((struct FM_FrameRect){10, 20, 100, 80}, 324, 216, record_piece, &record);
    assert(record.count == 4);
    expect_piece(record.pieces[3], -214, -116, 90, 90, 20, 10);
}

int main(void)
{
    canvas_and_edges();
    classic_corners_and_bars();
    assert(FM_BrightFrame_full[0] == 7728 && FM_BrightFrame_full[1] == 5152);
    return 0;
}
