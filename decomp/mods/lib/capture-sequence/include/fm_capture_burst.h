/* How far the camera is behind in a burst, and the settings that decide how
 * fast it catches up. */
#ifndef FM_CAPTURE_BURST_H
#define FM_CAPTURE_BURST_H

#include <stdint.h>

/* The RAW file of a picture. */
enum FM_CaptureRaw {
    FM_CAPTURE_RAW_NONE,
    FM_CAPTURE_RAW_UNCOMPRESSED,
    FM_CAPTURE_RAW_LOSSLESS,
    FM_CAPTURE_RAW_COMPRESSED,
};

/* The JPEG or HEIF file of a picture. */
enum FM_CapturePicture {
    FM_CAPTURE_PICTURE_NONE,
    FM_CAPTURE_PICTURE_NORMAL,
    FM_CAPTURE_PICTURE_FINE,
    FM_CAPTURE_PICTURE_SUPER_FINE,
};

enum FM_CaptureShutter {
    FM_CAPTURE_SHUTTER_MECHANICAL,
    FM_CAPTURE_SHUTTER_ELECTRONIC,
    FM_CAPTURE_SHUTTER_AUTOMATIC, /* stock picks, or a combination with the electronic front curtain */
};

struct FM_CaptureBurst {
    uint32_t waiting; /* pictures begun and not finished, with the one being exposed */
    uint32_t taken;   /* pictures since the release started */
    uint8_t raw;      /* enum FM_CaptureRaw */
    uint8_t picture;  /* enum FM_CapturePicture */
    uint8_t heif;     /* 1: the picture is a HEIF, 0: a JPEG or no picture */
    uint8_t shutter;  /* enum FM_CaptureShutter */
    uint8_t framesPerSecond; /* 0 = not a burst drive or unknown */
    uint8_t crop;     /* 1: the 1.25x crop is on */
};

/* The counts and the settings as they are now. 0, or -11 when a value is
 * outside what the body is known to use; `out` is then not written. From a
 * task; never waits. */
int FM_CaptureSequence_burst(struct FM_CaptureBurst *out);

#endif
