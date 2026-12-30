#ifndef FM_IMAGE_COMBINATION_H
#define FM_IMAGE_COMBINATION_H
/* The image-combination engine (FFF480) as a weighted sum of packed
 * Y0 Y1 Cb Cr rasters (stock's mode-7 geometry request, operation 4) and as a
 * masked blend of two (below).
 * Per byte, camera-measured:
 *
 *     out = clamp_u8((sum of weight_i * in_i + 128) >> 8)
 *
 * Weights are signed Q8, -256..256; chroma is not centered, so a weight sum
 * other than 256 scales Cb and Cr about 0, not 128. One full 4896 x 3264
 * pass takes about 155 ms on the X-E2S whether one or three sources are read
 * (output-bound, about 103 Mpixel/s); its completion runs on CPU0.
 *
 * Ownership. start takes stock's engine lock (image_geometry_initialize,
 * which blocks while stock or another caller holds it), so call it from a
 * task, never an interrupt. The job owns the engine and every raster it
 * names until poll or wait reports completion; only then is stock's lock
 * returned. A job that never completes keeps the lock: nothing releases
 * under a busy engine, and later starts refuse with BUSY. Stock drives the
 * engine only under the same lock (X70 1.10 call graph; the X-E2S routines
 * are identical): record_current_process_geometry and the s53c transfer
 * contexts. Its release waits for the engine to report ready before it gates
 * the clock, and the completion runs once per job, after the last strip.
 *
 * Memory. The engine reads and writes DRAM. Before start, the caller makes
 * every source and the output clean in memory (a CPU writer cleans its
 * lines); after completion, a CPU reader invalidates its cached copies of
 * the output. Any alias of an address may be passed. Output may be one of
 * the sources (in place), row for row. */

#define FM_IMAGE_COMBINATION_SOURCES 4u
#define FM_IMAGE_COMBINATION_WEIGHT_MAX 256

struct FM_ImageCombinationSource {
    const void *pixels;     /* first byte of the first row */
    unsigned int pitch;     /* bytes between rows */
    int weight;             /* signed Q8, -256..256 */
};

struct FM_ImageCombination {
    void *output;                           /* first byte of the first row */
    unsigned int output_pitch;              /* bytes between rows */
    unsigned int row_bytes, rows;           /* row_bytes a nonzero multiple of 4 (whole Y0 Y1 Cb Cr groups) */
    unsigned int count;                     /* sources, 1..FM_IMAGE_COMBINATION_SOURCES */
    struct FM_ImageCombinationSource sources[FM_IMAGE_COMBINATION_SOURCES];
};

/* Blend a picture into another under a mask, in place (mode 5, operation 3):
 *
 *     base += (picture - base) * w / 256, rounded
 *
 * w at pixel (x, y) is the mask read bilinearly at (x / 4, y / 4), across
 * first, then down, each cut to 8 bits. A byte of 255 leaves 1/256 of the
 * base. Both chroma bytes take their pair's first pixel. The engine can read
 * one mask byte past each row's last and two rows past the last: the caller
 * repeats the edge there. At 4896 pixels stock runs the last 96 as a strip of
 * their own, which reads the byte 8 before that one: the last 3 pixels of a
 * row mix in the weight 32 pixels to their left. Measured on the X-E2S at
 * 32 x 64 and, every byte, at 4896 x 3264 (135 ms in two jobs). */
#define FM_IMAGE_COMBINATION_MASK_SCALE 4u
struct FM_ImageCombinationBlend {
    void *base;                             /* 16-byte aligned, as picture */
    const void *picture;
    unsigned int pitch;                     /* bytes between rows of both, a multiple of 16 */
    unsigned int row_bytes, rows;           /* multiples of 32 and 16; on X-Processor Pro rows of 4 */
    const unsigned char *mask;              /* 8-byte aligned */
    unsigned int mask_pitch;                /* a multiple of 8 */
};

enum {
    FM_IMAGE_COMBINATION_OK = 0,
    FM_IMAGE_COMBINATION_RUNNING = 1,       /* poll: not complete yet */
    FM_IMAGE_COMBINATION_INVALID = -1,      /* geometry or weights out of range; nothing taken */
    FM_IMAGE_COMBINATION_BUSY = -2,         /* an earlier job still owns the engine */
    FM_IMAGE_COMBINATION_REFUSED = -3,      /* stock refused the request; the lock is returned */
    FM_IMAGE_COMBINATION_TIMED_OUT = -4,    /* wait: deadline passed, the job keeps the engine */
    FM_IMAGE_COMBINATION_IDLE = -5          /* poll or wait without a started job */
};

/* 0 when the job is well formed (also checked by start). */
int FM_ImageCombination_check(const struct FM_ImageCombination *job);

/* Starts the job and returns at once: OK, INVALID, BUSY or REFUSED. */
int FM_ImageCombination_start(const struct FM_ImageCombination *job);

/* The same for a blend; poll and wait finish either kind. */
int FM_ImageCombination_startBlend(const struct FM_ImageCombinationBlend *job);

/* OK once the started job has completed (the engine is then returned to
 * stock), RUNNING before that, IDLE without a job. Never blocks. */
int FM_ImageCombination_poll(void);

/* Polls until completion or until `milliseconds` have
 * passed since this call: OK, TIMED_OUT (the job and lock are kept; a later
 * poll or wait can still finish it) or IDLE. */
int FM_ImageCombination_wait(unsigned int milliseconds);

/* The reference law for one byte, for hosts and tests. */
static inline unsigned char FM_ImageCombination_byte(const unsigned char *in, const int *weights, unsigned int count)
{
    int sum = 128;
    unsigned int i;
    for (i = 0; i < count; ++i)
        sum += weights[i] * (int)in[i];
    sum >>= 8;
    return (unsigned char)(sum < 0 ? 0 : sum > 255 ? 255 : sum);
}

#endif
