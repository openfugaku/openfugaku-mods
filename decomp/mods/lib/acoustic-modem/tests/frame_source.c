/* Test-only frame source: SPEC section 6 frames and their waveform. */
#include <string.h>

#include "frame_source.h"

const fs_profile_t fs_profiles[AM_PROFILE_COUNT] = {
    {14, 10, 2, 10, 1, 4, 8}, /* robust */
    {6, 4, 1, 8, 2, 8, 6},    /* fast */
    {6, 4, 1, 94, 1, 6, 8},   /* ultra */
    {14, 10, 2, 94, 1, 6, 8}, /* ultra-robust */
};

static const uint8_t preamble[16] = {
    2, 8, 9, 12, 4, 14, 10, 15, 13, 7, 6, 3, 11, 1, 5, 0,
};

/* --- Trigonometry (no libm) --------------------------------------------- */

static double reduction(double x, double *y, int *quadrant)
{
    const double half_pi = 1.57079632679489661923;
    double q = x / half_pi;
    double qi = q >= 0.0 ? (double)(long long)(q + 0.5) : (double)(long long)(q - 0.5);
    *quadrant = (int)qi & 3;
    *y = x - qi * half_pi;
    return *y;
}

static double tsin(double x)
{
    double y;
    int quad;
    reduction(x, &y, &quad);
    {
        double y2 = y * y;
        double s = y * (1.0 - y2 / 6.0 * (1.0 - y2 / 20.0 * (1.0 - y2 / 42.0)));
        double c = 1.0 - y2 / 2.0 * (1.0 - y2 / 12.0 * (1.0 - y2 / 30.0 * (1.0 - y2 / 56.0)));
        switch (quad) {
        case 0: return s;
        case 1: return c;
        case 2: return -s;
        default: return -c;
        }
    }
}

static double tcos(double x)
{
    double y;
    int quad;
    reduction(x, &y, &quad);
    {
        double y2 = y * y;
        double s = y * (1.0 - y2 / 6.0 * (1.0 - y2 / 20.0 * (1.0 - y2 / 42.0)));
        double c = 1.0 - y2 / 2.0 * (1.0 - y2 / 12.0 * (1.0 - y2 / 30.0 * (1.0 - y2 / 56.0)));
        switch (quad) {
        case 0: return c;
        case 1: return -s;
        case 2: return -c;
        default: return s;
        }
    }
}

/* --- GF(256) and Reed-Solomon encoding ---------------------------------- */

static uint8_t g_exp[255];
static uint8_t g_log[256];
static int g_ready;

static void gf_init(void)
{
    int i;
    unsigned v = 1;
    if (g_ready) return;
    for (i = 0; i < 255; i++) {
        g_exp[i] = (uint8_t)v;
        g_log[v] = (uint8_t)i;
        v <<= 1;
        if (v & 0x100) v ^= 0x11d;
    }
    g_ready = 1;
}

static uint8_t gmul(uint8_t a, uint8_t b)
{
    int t;
    if (!a || !b) return 0;
    t = (int)g_log[a] + (int)g_log[b];
    if (t >= 255) t -= 255;
    return g_exp[t];
}

int fs_generator(int nsym, uint8_t *out)
{
    int i, j, len;
    if (nsym < 1 || nsym > 18) return -1;
    gf_init();
    out[0] = 1;
    len = 1;
    for (i = 0; i < nsym; i++) {
        uint8_t a = g_exp[i];
        out[len] = gmul(out[len - 1], a);
        for (j = len - 1; j >= 1; j--) out[j] = (uint8_t)(out[j] ^ gmul(out[j - 1], a));
        len++;
    }
    return 0;
}

int fs_rs_encode(const uint8_t *msg, int k, int nsym, uint8_t *out)
{
    uint8_t gen[20];
    uint8_t buf[255];
    int i, j;
    if (k <= 0 || nsym < 1 || nsym > 18 || k + nsym > 255) return -1;
    if (fs_generator(nsym, gen) != 0) return -1;
    memcpy(buf, msg, (size_t)k);
    memset(buf + k, 0, (size_t)nsym);
    for (i = 0; i < k; i++) {
        uint8_t c = buf[i];
        if (!c) continue;
        for (j = 1; j <= nsym; j++) buf[i + j] ^= gmul(gen[j], c);
    }
    memcpy(out, msg, (size_t)k);
    memcpy(out + k, buf + k, (size_t)nsym);
    return 0;
}

void fs_syndromes(const uint8_t *cw, int n, int nsym, uint8_t *out)
{
    int i, j;
    gf_init();
    for (i = 0; i < nsym; i++) {
        uint8_t x = g_exp[i];
        uint8_t s = 0;
        for (j = 0; j < n; j++) s = (uint8_t)(gmul(s, x) ^ cw[j]);
        out[i] = s;
    }
}

uint16_t fs_crc16(const uint8_t *p, unsigned n)
{
    uint16_t crc = 0xffff;
    unsigned i;
    int b;
    for (i = 0; i < n; i++) {
        crc = (uint16_t)(crc ^ (uint16_t)((uint16_t)p[i] << 8));
        for (b = 0; b < 8; b++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

int fs_body_nsym(int profile, unsigned body_bytes)
{
    const fs_profile_t *p = &fs_profiles[profile];
    unsigned n = (body_bytes + p->divisor - 1) / p->divisor;
    if (n < p->minimum) n = p->minimum;
    return (int)(n + (n & 1));
}

static unsigned emit(uint8_t *symbols, unsigned at, const uint8_t *bytes, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        symbols[at++] = (uint8_t)(bytes[i] >> 4);
        symbols[at++] = (uint8_t)(bytes[i] & 15);
    }
    return at;
}

int fs_build(const uint8_t *payload, unsigned len, int profile, uint8_t *symbols, unsigned cap)
{
    return fs_build_version(payload, len, profile, 1, symbols, cap);
}

int fs_build_version(const uint8_t *payload, unsigned len, int profile, int version,
                     uint8_t *symbols, unsigned cap)
{
    uint8_t body[AM_MAX_PAYLOAD + 2];
    uint8_t codeword[AM_MAX_PAYLOAD + 2 + 18];
    uint8_t header[6];
    uint16_t crc;
    unsigned at = 0, body_bytes, total;
    int nsym;

    if (profile < 0 || profile >= AM_PROFILE_COUNT) return -1;
    if (len < 1 || len > AM_MAX_PAYLOAD) return -1;
    memcpy(body, payload, len);
    crc = fs_crc16(payload, len);
    body[len] = (uint8_t)(crc >> 8);
    body[len + 1] = (uint8_t)(crc & 0xff);
    body_bytes = len + 2;
    nsym = fs_body_nsym(profile, body_bytes);

    header[0] = (uint8_t)version;
    header[1] = (uint8_t)len;
    if (fs_rs_encode(header, 2, 4, codeword) != 0) return -1;
    total = 16 + 12 + 2 * (body_bytes + (unsigned)nsym);
    if (total > cap) return -1;

    memcpy(symbols + at, preamble, 16);
    at += 16;
    at = emit(symbols, at, codeword, 6);
    if (fs_rs_encode(body, (int)body_bytes, nsym, codeword) != 0) return -1;
    at = emit(symbols, at, codeword, body_bytes + (unsigned)nsym);
    return (int)at;
}

double fs_tone_hz(int profile, int k)
{
    const fs_profile_t *p = &fs_profiles[profile];
    return (double)(p->tone0_bin + (unsigned)k * p->tone_step) * (double)FS_RATE / 256.0;
}

unsigned fs_modulate(const uint8_t *symbols, unsigned count, int profile, float *out, unsigned cap)
{
    const fs_profile_t *p = &fs_profiles[profile];
    unsigned ns = p->symbol_blocks * 128;
    unsigned fade = 96;
    unsigned total = 2 * FS_LEAD + count * ns;
    unsigned i, n;

    if (total > cap) return 0;
    memset(out, 0, total * sizeof(float));
    if (fade > p->guard_blocks * 128) fade = p->guard_blocks * 128;
    for (i = 0; i < count; i++) {
        double f = fs_tone_hz(profile, symbols[i]);
        for (n = 0; n < ns; n++) {
            double env = 1.0;
            if (n < fade) env = 0.5 - 0.5 * tcos(3.14159265358979323846 * (double)n / (double)fade);
            else if (n + fade >= ns)
                env = 0.5 - 0.5 * tcos(3.14159265358979323846 * (double)(ns - 1 - n) / (double)fade);
            out[FS_LEAD + i * ns + n] =
                (float)(0.8 * env * tsin(2.0 * 3.14159265358979323846 * f * (double)(i * ns + n) / (double)FS_RATE));
        }
    }
    return total;
}

void fs_interleave(const float *mono, unsigned n, double scale, double right, int16_t *stereo)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        double v = (double)mono[i] * scale;
        double w = v * right;
        long l = (long)(v >= 0.0 ? v * 32767.0 + 0.5 : v * 32767.0 - 0.5);
        long r = (long)(w >= 0.0 ? w * 32767.0 + 0.5 : w * 32767.0 - 0.5);
        if (l > 32767) l = 32767;
        if (l < -32768) l = -32768;
        if (r > 32767) r = 32767;
        if (r < -32768) r = -32768;
        stereo[2 * i] = (int16_t)l;
        stereo[2 * i + 1] = (int16_t)r;
    }
}

static double sinc_pi(double x)
{
    const double pi = 3.14159265358979323846;
    if (x > -1e-9 && x < 1e-9) return 1.0;
    return tsin(pi * x) / (pi * x);
}

/* Band-limited interpolation, the way a player's resampler works: a Hann
 * windowed sinc of 32 taps. Two-point linear interpolation distorts near
 * 20 kHz too much to test the near-ultrasonic profile (see
 * fs_resample_linear). */
unsigned fs_resample(const float *in, unsigned n, double ratio, float *out, unsigned cap)
{
    const int half = 16;
    double cutoff = ratio > 1.0 ? 0.92 / ratio : 0.92;
    unsigned out_len, m;
    if (ratio <= 0.0 || n == 0) return 0;
    out_len = (unsigned)((double)n / ratio);
    if (out_len > cap) return 0;
    for (m = 0; m < out_len; m++) {
        double t = (double)m * ratio;
        int first = (int)t - half + 1;
        double acc = 0.0, weight = 0.0;
        int k;
        for (k = 0; k < 2 * half; k++) {
            int i = first + k;
            double d, w;
            if (i < 0 || i >= (int)n) continue;
            d = t - (double)i;
            w = sinc_pi(cutoff * d) * (0.5 + 0.5 * tcos(3.14159265358979323846 * d / (double)half));
            acc += (double)in[i] * w;
            weight += w;
        }
        out[m] = weight > 0.0 ? (float)(acc / weight) : 0.0f;
    }
    return out_len;
}

unsigned fs_resample_linear(const float *in, unsigned n, double ratio, float *out, unsigned cap)
{
    unsigned out_len, m;
    if (ratio <= 0.0 || n == 0) return 0;
    out_len = (unsigned)((double)(n - 1) / ratio);
    if (out_len > cap) return 0;
    for (m = 0; m < out_len; m++) {
        double t = (double)m * ratio;
        unsigned i = (unsigned)t;
        double f = t - (double)i;
        if (i + 1 < n) out[m] = (float)((1.0 - f) * (double)in[i] + f * (double)in[i + 1]);
        else out[m] = in[n - 1];
    }
    return out_len;
}

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

void fs_add_noise(float *samples, unsigned n, double rms, uint32_t seed)
{
    unsigned i;
    if (rms <= 0.0) return;
    for (i = 0; i < n; i++) {
        double sum = 0.0;
        int k;
        for (k = 0; k < 12; k++)
            sum += (double)(next_random(&seed) >> 8) / 16777216.0;
        samples[i] += (float)((sum - 6.0) * rms);
    }
}

int fs_symbols_match(const uint8_t *symbols, unsigned count, const char *hex)
{
    unsigned at = 0;
    const char *p = hex;
    while (*p) {
        int digit;
        char c = *p++;
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') continue;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return -1;
        if (at >= count) return -1;
        if (symbols[at] != (uint8_t)digit) return (int)at + 1;
        at++;
    }
    return at == count ? 0 : -1;
}
