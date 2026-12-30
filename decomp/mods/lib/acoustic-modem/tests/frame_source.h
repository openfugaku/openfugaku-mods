/* Test-only frame source: builds SPEC section 6 frames and their waveform.
 * Written independently of the library (its own GF tables, CRC, tone table and
 * modulator) so a match between the two is evidence. Not compiled into mods. */
#ifndef FRAME_SOURCE_H
#define FRAME_SOURCE_H

#include <stdint.h>

#include "acoustic_modem.h"

#define FS_RATE 48000
#define FS_LEAD 12000        /* 0.25 s of silence (SPEC 1.1) */
#define FS_MAX_SYMBOLS 512
#define FS_MAX_SAMPLES (2 * FS_LEAD + FS_MAX_SYMBOLS * 1792)

/* Profile geometry, indexed by AM_PROFILE_*. */
typedef struct {
    unsigned symbol_blocks;
    unsigned window_blocks;
    unsigned guard_blocks;
    unsigned tone0_bin;
    unsigned tone_step;
    unsigned divisor;
    unsigned minimum;
} fs_profile_t;

extern const fs_profile_t fs_profiles[AM_PROFILE_COUNT];

int fs_body_nsym(int profile, unsigned body_bytes);
int fs_build(const uint8_t *payload, unsigned len, int profile, uint8_t *symbols, unsigned cap);
/* The same frame with another header version (a frame of another format, for
 * the NOT_RECIPE check). */
int fs_build_version(const uint8_t *payload, unsigned len, int profile, int version,
                     uint8_t *symbols, unsigned cap);
unsigned fs_modulate(const uint8_t *symbols, unsigned count, int profile, float *out, unsigned cap);

/* Interleave a mono float waveform into 16-bit stereo, scaling by `scale`
 * (1.0 = full scale) and giving the right channel `right` gain. */
void fs_interleave(const float *mono, unsigned n, double scale, double right, int16_t *stereo);

/* Resample by `ratio` (out[m] = in[m * ratio]): a windowed-sinc resampler,
 * as a player does. fs_resample_linear is two-point interpolation, which is
 * only adequate for the audible profiles. */
unsigned fs_resample(const float *in, unsigned n, double ratio, float *out, unsigned cap);
unsigned fs_resample_linear(const float *in, unsigned n, double ratio, float *out, unsigned cap);

/* Add white noise with the given RMS to a copy of the waveform. */
void fs_add_noise(float *samples, unsigned n, double rms, uint32_t seed);

/* Encoder pieces, so the checks can compare them with the SPEC tables. */
uint16_t fs_crc16(const uint8_t *p, unsigned n);
int fs_generator(int nsym, uint8_t *out); /* nsym + 1 coefficients, highest first */
int fs_rs_encode(const uint8_t *msg, int k, int nsym, uint8_t *out);
void fs_syndromes(const uint8_t *cw, int n, int nsym, uint8_t *out);

/* Compare `count` symbols with a hex string (one digit per symbol, whitespace
 * ignored). 0 when equal. */
int fs_symbols_match(const uint8_t *symbols, unsigned count, const char *hex);

#endif /* FRAME_SOURCE_H */
