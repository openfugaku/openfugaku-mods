/* Stock's counts and setting codes to FM_CaptureBurst. No stock name: host
 * tested. The codes are in NOTES.md. */
#ifndef FM_CAPTURE_SEQUENCE_XP5_BURST_H
#define FM_CAPTURE_SEQUENCE_XP5_BURST_H

#include "../include/fm_capture_burst.h"

enum { FM_CAPTURE_SEQUENCE_XP5_RECORDS = 511 }; /* entries in stock's list of pictures in work */

struct FM_CaptureSequenceXp5_Stock {
    uint32_t waiting, taken;
    int quality, compression, heif, shutter, drive, speed, crop;
};

/* Pictures per second of a speed in use; 0 for a code no still burst has. */
static inline uint8_t FM_CaptureSequenceXp5_speed(int code)
{
    static const uint8_t speeds[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 20, 30, 40};
    return code >= 0 && code < (int)sizeof speeds ? speeds[code] : 0;
}

static inline int FM_CaptureSequenceXp5_decode(const struct FM_CaptureSequenceXp5_Stock *stock,
                                               struct FM_CaptureBurst *out)
{
    /* Fine, Normal, Fine + RAW, Normal + RAW, RAW, Super Fine, Super Fine + RAW. */
    static const struct { uint8_t picture, raw; } qualities[] = {
        {FM_CAPTURE_PICTURE_FINE, 0},   {FM_CAPTURE_PICTURE_NORMAL, 0},     {FM_CAPTURE_PICTURE_FINE, 1},
        {FM_CAPTURE_PICTURE_NORMAL, 1}, {FM_CAPTURE_PICTURE_NONE, 1},       {FM_CAPTURE_PICTURE_SUPER_FINE, 0},
        {FM_CAPTURE_PICTURE_SUPER_FINE, 1},
    };
    static const uint8_t compressions[] = {
        FM_CAPTURE_RAW_UNCOMPRESSED, FM_CAPTURE_RAW_LOSSLESS, FM_CAPTURE_RAW_COMPRESSED,
    };
    if (stock->waiting > FM_CAPTURE_SEQUENCE_XP5_RECORDS || stock->quality < 0 || stock->quality > 6 ||
        stock->compression < 0 || stock->compression > 2 || stock->heif < 0 || stock->heif > 1 ||
        stock->shutter < 0 || stock->shutter > 6 || stock->crop < 0 || stock->crop > 1)
        return -11;
    const uint8_t picture = qualities[stock->quality].picture;
    *out = (struct FM_CaptureBurst){
        .waiting = stock->waiting,
        .taken = stock->taken,
        .raw = qualities[stock->quality].raw ? compressions[stock->compression] : FM_CAPTURE_RAW_NONE,
        .picture = picture,
        .heif = picture != FM_CAPTURE_PICTURE_NONE && stock->heif == 1,
        .shutter = stock->shutter == 0   ? FM_CAPTURE_SHUTTER_MECHANICAL
                   : stock->shutter == 1 ? FM_CAPTURE_SHUTTER_ELECTRONIC
                                         : FM_CAPTURE_SHUTTER_AUTOMATIC,
        /* 1 is a burst, 2 one with pre-shots; the rest are brackets and the like. */
        .framesPerSecond = stock->drive == 1 || stock->drive == 2 ? FM_CaptureSequenceXp5_speed(stock->speed) : 0,
        .crop = stock->crop == 1, /* 1.25x */
    };
    return 0;
}

#endif
