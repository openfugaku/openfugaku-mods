#ifndef FM_RAW_CONVERSION_SAMPLES_H
#define FM_RAW_CONVERSION_SAMPLES_H
#include <stdint.h>

/* The RAW samples a playback RAW CONVERSION is about to develop. A mod may
 * change them first; the RAF file on the SD card stays as it is. */

struct FM_RawConversionSamples {
    uint16_t *samples;      /* the first sample of the file's first row */
    uint32_t stride;        /* samples from one row to the next, as in the file */
    uint32_t width, height; /* samples of a row the camera develops, and rows */
    /* Memory the camera overwrites when it develops: free until the handler
     * returns, and larger than the file's samples. */
    uint8_t *scratch;
    uint32_t scratch_bytes;
};

/* Runs each time the camera develops the open conversion, on the task that
 * develops it, while stock shows its processing screen. It may take seconds,
 * and waits only with FM_RawConversionSamples_wait. Stock keeps the samples
 * while the conversion stays open, so the next development starts from what
 * the handler left. */
typedef void (*FM_RawConversionSamplesHandler)(const struct FM_RawConversionSamples *samples);

/* One handler at a time; 0 removes it. */
void FM_RawConversionSamples_setHandler(FM_RawConversionSamplesHandler handler);

/* Only from the handler. Lets other tasks run. */
void FM_RawConversionSamples_wait(unsigned int milliseconds);
/* Only from the handler. Call it after the SD card or another task wrote
 * samples or scratch and before reading them, and before returning. */
void FM_RawConversionSamples_sync(void);

/* The picture selected in playback: drive, folder and name, such as
 * "A:\DCIM\105_FUJI\DSCF5371.RAF". A picture saved as RAW and JPEG is named
 * by its JPEG. */
const char *FM_RawConversionSamples_selectedPath(void);

#endif
