/* SP-3 messages, capability limits, square crop and picture bytes. */
#include "fm_instax_share.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { SIDE = 800 };
static unsigned int picture[SIDE * SIDE / 2];
static unsigned char whole[FM_InstaxShareSquare_RGB_BYTES], pieces[FM_InstaxShareSquare_RGB_BYTES + 5000];

static int clamp(double value) { return value < 0 ? 0 : value > 255 ? 255 : (int)value; }

/* The upright picture's pixel at (column, row), turned one quarter at a time. */
static void stored(int turns, int column, int row, int *x, int *y)
{
    *x = column;
    *y = row;
    while (turns--) {
        const int previous = *x;
        *x = *y;
        *y = SIDE - 1 - previous;
    }
}

static void messages(void)
{
    unsigned char message[64];
    memset(message, 0xee, sizeof message);
    FM_InstaxShare_formatPayload(message + 12, FM_InstaxShareFormat_RGB, FM_InstaxShareSquare_RGB_BYTES);
    CHECK(FM_InstaxShare_finishRequest(message, FM_InstaxShareCommand_FORMAT, 0x01020304, 1234, 12) == 28);
    const unsigned char expected[24] = {'$', 0x51, 0, 28, 1, 2, 3, 4, 0x04, 0xd2, 0, 0,
                                        0x10, 0, 0x00, 0x1d, 0x4c, 0x00};
    CHECK(!memcmp(message, expected, sizeof expected));
    unsigned int sum = 0;
    for (int index = 0; index < 24; ++index) sum += message[index];
    CHECK(((unsigned int)message[24] << 8 | message[25]) == (~sum & 0xffff));
    CHECK(message[26] == '\r' && message[27] == '\n' && message[28] == 0xee);
}

static void printers(void)
{
    unsigned char reply[36] = {0};
    memcpy(reply + 16, "SP-3", 4);
    CHECK(FM_InstaxShare_isSp3(reply, 30));
    CHECK(!FM_InstaxShare_isSp3(reply, 19));
    reply[19] = '2';
    CHECK(!FM_InstaxShare_isSp3(reply, 30));
    memcpy(reply + 16, "instax2013", 10);
    CHECK(!FM_InstaxShare_isSp3(reply, 30));

    /* What an SP-3 answered an X-E2S on 2026-12-23, from its size to its format bits. */
    const unsigned char square[16] = {3, 0x20, 3, 0x20, 1, 0, 0, 0x0a, 0, 0, 0, 0, 0xea, 0x60, 0x12, 0};
    memcpy(reply + 16, square, 16);
    CHECK(FM_InstaxShare_squareChunk(reply, 36) == 60000);
    CHECK(!FM_InstaxShare_squareChunk(reply, 31));
    reply[0x1e] = 2;
    CHECK(!FM_InstaxShare_squareChunk(reply, 36));
    reply[0x1f] = 0x10; /* Not the format byte. */
    CHECK(!FM_InstaxShare_squareChunk(reply, 36));
    reply[0x1e] = 0x10; reply[0x1f] = 0;
    reply[0x11] = 0x58; reply[0x10] = 2; /* An SP-2's 600 x 800. */
    CHECK(!FM_InstaxShare_squareChunk(reply, 36));
    reply[0x10] = 3; reply[0x11] = 0x20;
    reply[0x1c] = 0xff; reply[0x1d] = 0xff;
    CHECK(FM_InstaxShare_squareChunk(reply, 36) == 0xffff);
}

static void crops(void)
{
    struct FM_InstaxShareCrop crop = FM_InstaxShare_squareCrop(1920, 1280);
    CHECK(crop.x == 320 && crop.y == 0 && crop.side == 1280);
    crop = FM_InstaxShare_squareCrop(1080, 1080);
    CHECK(crop.x == 0 && crop.y == 0 && crop.side == 1080);
    crop = FM_InstaxShare_squareCrop(1918, 1079);
    CHECK(crop.side == 1076 && crop.y == 1 && !(crop.x & 1) && crop.x + crop.side <= 1918);
    crop = FM_InstaxShare_squareCrop(160, 1280);
    CHECK(crop.x == 0 && crop.y == 560 && crop.side == 160);
}

static void rows(void)
{
    unsigned int seed = 1;
    for (int index = 0; index < SIDE * SIDE / 2; ++index) {
        seed = seed * 1664525u + 1013904223u;
        picture[index] = seed ^ seed >> 13;
    }
    for (int turns = 0; turns < 4; ++turns) {
        FM_InstaxShare_squareRgb(whole, picture, turns, 0, sizeof whole);
        for (int row = 0; row < SIDE; ++row) {
            const unsigned char *line = whole + (SIDE - 1 - row) * SIDE * 3;
            for (int column = 0; column < SIDE; ++column) {
                int x, y;
                stored(turns, column, row, &x, &y);
                const unsigned int pair = picture[y * (SIDE / 2) + x / 2];
                const double luma = x & 1 ? pair >> 8 & 255 : pair & 255;
                const double cb = (double)(pair >> 16 & 255) - 128, cr = (double)(pair >> 24) - 128;
                CHECK(abs(line[column] - clamp(luma + 1.402 * cr)) <= 1);
                CHECK(abs(line[SIDE + column] - clamp(luma - 0.34414 * cb - 0.71414 * cr)) <= 1);
                CHECK(abs(line[SIDE * 2 + column] - clamp(luma + 1.772 * cb)) <= 1);
            }
        }
        /* Chunks that split pixels, planes and rows give the same bytes, then zeros. */
        memset(pieces, 0xee, sizeof pieces);
        int offset = 0;
        for (; offset < (int)sizeof whole; offset += 4999)
            FM_InstaxShare_squareRgb(pieces + offset, picture, turns, offset, 4999);
        CHECK(!memcmp(pieces, whole, sizeof whole));
        for (int index = sizeof whole; index < offset; ++index) CHECK(pieces[index] == 0);
        CHECK(pieces[offset] == 0xee);
    }
}

int main(void)
{
    messages();
    printers();
    crops();
    rows();
    return 0;
}
