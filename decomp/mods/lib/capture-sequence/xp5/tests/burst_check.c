#undef NDEBUG
#include <assert.h>
#include <string.h>

#include "burst.h"

/* RAW lossless, electronic, a burst at 40, crop off. */
static const struct FM_CaptureSequenceXp5_Stock known = {
    .waiting = 12, .taken = 34, .quality = 4, .compression = 1, .shutter = 1, .drive = 1, .speed = 14, .crop = 0,
};

static struct FM_CaptureBurst decoded(struct FM_CaptureSequenceXp5_Stock stock)
{
    struct FM_CaptureBurst out;
    assert(FM_CaptureSequenceXp5_decode(&stock, &out) == 0);
    return out;
}

static void refused(struct FM_CaptureSequenceXp5_Stock stock)
{
    struct FM_CaptureBurst out, before;
    memset(&out, 0x5a, sizeof out);
    before = out;
    assert(FM_CaptureSequenceXp5_decode(&stock, &out) == -11);
    assert(!memcmp(&out, &before, sizeof out));
}

#define WITH(field, value) ({ struct FM_CaptureSequenceXp5_Stock s = known; s.field = (value); s; })

int main(void)
{
    struct FM_CaptureBurst out = decoded(known);
    assert(out.waiting == 12 && out.taken == 34 && out.raw == FM_CAPTURE_RAW_LOSSLESS);
    assert(out.picture == FM_CAPTURE_PICTURE_NONE && !out.heif && out.shutter == FM_CAPTURE_SHUTTER_ELECTRONIC);
    assert(out.framesPerSecond == 40 && !out.crop);

    assert(decoded(WITH(waiting, 511)).waiting == 511);
    refused(WITH(waiting, 512));
    refused(WITH(waiting, 0xffffffffu));
    assert(decoded(WITH(taken, 0xffffffffu)).taken == 0xffffffffu);

    static const struct { int picture, raw; } quality[] = {
        {FM_CAPTURE_PICTURE_FINE, 0}, {FM_CAPTURE_PICTURE_NORMAL, 0}, {FM_CAPTURE_PICTURE_FINE, 1},
        {FM_CAPTURE_PICTURE_NORMAL, 1}, {FM_CAPTURE_PICTURE_NONE, 1}, {FM_CAPTURE_PICTURE_SUPER_FINE, 0},
        {FM_CAPTURE_PICTURE_SUPER_FINE, 1},
    };
    for (int i = 0; i < 7; ++i) {
        out = decoded(WITH(quality, i));
        assert(out.picture == quality[i].picture);
        assert(out.raw == (quality[i].raw ? FM_CAPTURE_RAW_LOSSLESS : FM_CAPTURE_RAW_NONE));
        /* HEIF is about the picture: RAW alone has none. */
        struct FM_CaptureSequenceXp5_Stock heif = WITH(quality, i);
        heif.heif = 1;
        assert(decoded(heif).heif == (quality[i].picture != FM_CAPTURE_PICTURE_NONE));
    }
    refused(WITH(quality, 7));
    refused(WITH(quality, -1));

    assert(decoded(WITH(compression, 0)).raw == FM_CAPTURE_RAW_UNCOMPRESSED);
    assert(decoded(WITH(compression, 1)).raw == FM_CAPTURE_RAW_LOSSLESS);
    assert(decoded(WITH(compression, 2)).raw == FM_CAPTURE_RAW_COMPRESSED);
    refused(WITH(compression, 3));
    refused(WITH(compression, -1));
    refused(WITH(heif, 2));
    refused(WITH(heif, -1));

    assert(decoded(WITH(shutter, 0)).shutter == FM_CAPTURE_SHUTTER_MECHANICAL);
    for (int i = 2; i <= 6; ++i)
        assert(decoded(WITH(shutter, i)).shutter == FM_CAPTURE_SHUTTER_AUTOMATIC);
    refused(WITH(shutter, 7));
    refused(WITH(shutter, -1));

    assert(decoded(WITH(crop, 1)).crop == 1);
    refused(WITH(crop, 2));
    refused(WITH(crop, -1));

    static const int speeds[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 20, 30, 40};
    for (int i = 0; i < 15; ++i)
        assert(decoded(WITH(speed, i)).framesPerSecond == speeds[i]);
    /* An unknown speed or drive is no reason to hide the counts. */
    assert(decoded(WITH(speed, 15)).framesPerSecond == 0);
    assert(decoded(WITH(speed, -1)).framesPerSecond == 0);
    assert(decoded(WITH(drive, 2)).framesPerSecond == 40);
    assert(decoded(WITH(drive, 0)).framesPerSecond == 0);
    for (int i = 3; i <= 13; ++i)
        assert(decoded(WITH(drive, i)).framesPerSecond == 0);
    assert(decoded(WITH(drive, -1)).framesPerSecond == 0);
    return 0;
}
