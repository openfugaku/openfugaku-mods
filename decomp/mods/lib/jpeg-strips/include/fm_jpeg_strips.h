#ifndef FM_JPEG_STRIPS_H
#define FM_JPEG_STRIPS_H

#include <stdint.h>

struct FM_JpegStripsEngine {
    uint32_t jobs, ms, waits, callback, status, bytes;
    int wait_rc;
};
struct FM_JpegStripsDimensions { uint32_t width, height; };
struct FM_JpegStripsScaler { int acquire, start, stop, release; };

/* One worker at a time. The caller owns cache maintenance and supplies
 * packed 4:2:2 buffers. Decode needs full-resolution space even though the
 * result is half size. Return 1 on completion; check the engine status and
 * output size before using the result. No DMA remains pending on return. */
int FM_JpegStrips_begin(void);
int FM_JpegStrips_decode(struct FM_JpegStripsEngine *engine, struct FM_JpegStripsDimensions *out,
                         unsigned width, unsigned height, const uint8_t *jpeg, unsigned bytes,
                         uint8_t *plane);
int FM_JpegStrips_resize(struct FM_JpegStripsEngine *engine, struct FM_JpegStripsScaler *result,
                         const uint8_t *plane, unsigned width, unsigned height,
                         uint8_t *output, unsigned output_width);
int FM_JpegStrips_encode(struct FM_JpegStripsEngine *engine, const uint8_t *plane,
                         unsigned width, unsigned height, const uint8_t quant[2][64],
                         uint8_t *jpeg, unsigned capacity);

#endif
