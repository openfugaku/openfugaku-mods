#include "output.h"
#include "fit.h"
#include "fit_data.generated.h"

#define PI 3.14159265358979323846

static int clip_int(int value, int lo, int hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

static float clip_float(float value, float lo, float hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

static double clip_double(double value, double lo, double hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

/* numpy.rint: round half to even, independent of the current rounding mode. */
static int nearest(double value)
{
    int whole = (int)value;
    double fraction = value - whole;
    if (fraction > .5 || (fraction == .5 && (whole & 1)))
        return whole + 1;
    if (fraction < -.5 || (fraction == -.5 && (whole & 1)))
        return whole - 1;
    return whole;
}

static void ycc(const double rgb[3], double yuv[3])
{
    /* NumPy's BLAS path fuses the accumulation. That matters when a
     * subsequent nearest-even conversion is within one ULP of a tie. */
    double y = __builtin_fma(.114, rgb[2], __builtin_fma(.299, rgb[0], .587 * rgb[1]));
    yuv[0] = y;
    yuv[1] = 128 + (rgb[2] - y) / 1.772;
    yuv[2] = 128 + (rgb[0] - y) / 1.402;
}

uint32_t FM_Lut_packResidual(const float target[3], const float coords[3])
{
    double target_rgb[3], coords_rgb[3], target_ycc[3], coords_ycc[3];
    for (unsigned c = 0; c < 3; ++c) {
        target_rgb[c] = 255.0f * target[c];
        coords_rgb[c] = 255.0f * coords[c];
    }
    ycc(target_rgb, target_ycc);
    ycc(coords_rgb, coords_ycc);
    uint32_t lanes[3];
    for (unsigned c = 0; c < 3; ++c) {
        float delta = (float)(target_ycc[c] - coords_ycc[c]);
        lanes[c] = (uint32_t)((clip_float(delta, -128, 127) + 128.0) *
                              (c ? 8 : 4) + .5);
    }
    return lanes[1] | (lanes[0] << 11) | (lanes[2] << 21);
}

/* What a prepared still shows of a flat span (lut3d_rgb_still_dither): the
 * one-word lookup, whose 8-bit fraction the rank pattern turns into single
 * code steps. The result is the mean over that pattern, saturation included. */
static void residual(const uint32_t *nodes, const int packed[3], double shown[3])
{
    int y = packed[0], cb = packed[1] - 128, cr = packed[2] - 128;
    int lookup[3] = {
        y + ((359 * cr + 192) >> 8),
        y - ((183 * cr + 88 * cb + 64) >> 8),
        y + ((454 * cb + 192) >> 8),
    };
    static const unsigned strides[3] = {1, 17, 289};
    unsigned offset = 0, entries[3];
    for (unsigned c = 0; c < 3; ++c) {
        unsigned code = (unsigned)clip_int(lookup[c], 0, 255);
        unsigned lower = code / 16;
        unsigned width = 16 - (lower == 15);
        unsigned phase = ((code - lower * 16) * 256 + width / 2) / width;
        offset += lower * strides[c];
        entries[c] = (phase << 10) | strides[c];
    }
    /* Descending phase, then descending stride, as the packed sort does. */
    for (unsigned i = 1; i < 3; ++i) {
        unsigned entry = entries[i], at = i;
        while (at && entry > entries[at - 1]) {
            entries[at] = entries[at - 1];
            --at;
        }
        entries[at] = entry;
    }
    unsigned summed[3] = {0, 0, 0}, previous = 32;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned fraction = i < 3 ? entries[i] >> 13 : 0;
        unsigned word = nodes[offset];
        unsigned weight = previous - fraction;
        summed[0] += weight * ((word >> 11) & 1023);
        summed[1] += weight * (word & 2047);
        summed[2] += weight * (word >> 21);
        previous = fraction;
        if (i < 3)
            offset += entries[i] & 1023;
    }
    for (unsigned c = 0; c < 3; ++c) {
        unsigned bits = c ? 8 : 7;
        int base = packed[c] + (int)(summed[c] >> bits) - 128;
        int floor = clip_int(base, 0, 255);
        shown[c] = floor + (clip_int(base + 1, 0, 255) - floor) *
            ((summed[c] & ((1u << bits) - 1)) / (double)(1u << bits));
    }
}

void FM_Lut_render(const struct FM_LutCandidate *candidate,
                   const uint16_t address[3], double rgb[3])
{
    for (unsigned c = 0; c < 3; ++c) {
        const int16_t *row = &candidate->matrix[c * 3];
        int mixed = (row[0] * address[0] + row[1] * address[1] +
                     row[2] * address[2] + 512) >> 10;
        unsigned code = (unsigned)clip_int(mixed, 0, 4095);
        unsigned point = FM_LutFit_curveCode(code, candidate->points[candidate->channels == 1 ? 0 : c]);
        rgb[c] = (point * 255 + 8191) / 16383;
    }
    double yuv[3];
    int packed[3];
    ycc(rgb, yuv);
    for (unsigned c = 0; c < 3; ++c)
        packed[c] = clip_int(nearest(yuv[c]), 0, 255);
    if (candidate->nodes) {
        /* The dithered mean is not rounded to output codes. */
        double shown[3];
        residual(candidate->nodes, packed, shown);
        double sy = shown[0], scb = shown[1] - 128, scr = shown[2] - 128;
        rgb[0] = clip_double(sy + 1.402 * scr, 0, 255) / 255.0;
        rgb[1] = clip_double(sy - (.299 * 1.402 * scr + .114 * 1.772 * scb) / .587, 0, 255) / 255.0;
        rgb[2] = clip_double(sy + 1.772 * scb, 0, 255) / 255.0;
        return;
    }

    int y = packed[0], cb = packed[1] - 128, cr = packed[2] - 128;
    rgb[0] = clip_int(nearest(y + 1.402 * cr), 0, 255) / 255.0;
    rgb[1] = clip_int(nearest(y - (.299 * 1.402 * cr + .114 * 1.772 * cb) / .587), 0, 255) / 255.0;
    rgb[2] = clip_int(nearest(y + 1.772 * cb), 0, 255) / 255.0;
}

/* These arguments are bounded by the scorer, so range reduction does not
 * need a general firmware libm or special handling of non-finite inputs. */
static double score_sin(double angle)
{
    while (angle > PI)
        angle -= 2 * PI;
    while (angle < -PI)
        angle += 2 * PI;
    if (angle > PI / 2)
        angle = PI - angle;
    else if (angle < -PI / 2)
        angle = -PI - angle;
    double q = angle * angle;
    return angle * (1 - q * (1.0 / 6 - q * (1.0 / 120 - q * (1.0 / 5040 -
           q * (1.0 / 362880 - q * (1.0 / 39916800 - q * (1.0 / 6227020800 -
           q * (1.0 / 1307674368000 - q / 355687428096000.0))))))));
}

static double score_cos(double angle)
{
    return score_sin(angle + PI / 2);
}

static double score_hue(double y, double x)
{
    double ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax == 0 && ay == 0)
        return 0;
    double ratio = ax >= ay ? ay / ax : ax / ay;
    double offset = 0;
    if (ratio > .4142135623730950488) {
        ratio = (ratio - 1) / (ratio + 1);
        offset = PI / 4;
    }
    double q = ratio * ratio;
    double angle = offset + ratio * (1 - q * (1.0 / 3 - q * (1.0 / 5 -
                   q * (1.0 / 7 - q * (1.0 / 9 - q * (1.0 / 11 - q * (1.0 / 13 -
                   q * (1.0 / 15 - q * (1.0 / 17 - q * (1.0 / 19 - q / 21))))))))));
    if (ay > ax)
        angle = PI / 2 - angle;
    if (x < 0)
        angle = PI - angle;
    return y < 0 ? 2 * PI - angle : angle;
}

static double score_exp(double x)
{
    if (x < -32)
        return 0;
    /* Here x is nonpositive. Degree 9 at x/256 has <3e-16 truncation
     * error, then eight squarings restore the exponent. */
    double t = x / 256;
    double term = 1, total = 1;
    for (unsigned i = 1; i <= 9; ++i) {
        term *= t / i;
        total += term;
    }
    for (unsigned i = 0; i < 8; ++i)
        total *= total;
    return total;
}

static double chroma_factor(double c)
{
    double square = c * c;
    double seventh = square * square * square * c;
    return __builtin_sqrt(seventh / (seventh + 6103515625.0)); /* 25^7 */
}

double FM_Lut_deltaE(const double a[3], const double b[3])
{
    double c1 = __builtin_sqrt(a[1] * a[1] + a[2] * a[2]);
    double c2 = __builtin_sqrt(b[1] * b[1] + b[2] * b[2]);
    double g = 1.5 - .5 * chroma_factor((c1 + c2) / 2);
    double a1 = g * a[1], a2 = g * b[1];
    c1 = __builtin_sqrt(a1 * a1 + a[2] * a[2]);
    c2 = __builtin_sqrt(a2 * a2 + b[2] * b[2]);
    double h1 = score_hue(a[2], a1), h2 = score_hue(b[2], a2);
    double delta_hue = h2 - h1, mean_hue = (h1 + h2) / 2;
    if (c1 * c2 == 0) {
        delta_hue = 0;
        mean_hue = h1 + h2;
    } else {
        if (delta_hue > PI || delta_hue < -PI)
            mean_hue += mean_hue < PI ? PI : -PI;
        if (delta_hue >= PI || delta_hue < -PI)
            delta_hue += delta_hue >= PI ? -2 * PI : 2 * PI;
    }

    double light = (a[0] + b[0]) / 2 - 50, mean_chroma = (c1 + c2) / 2;
    double t = 1 - .17 * score_cos(mean_hue - PI / 6) + .24 * score_cos(2 * mean_hue) +
               .32 * score_cos(3 * mean_hue + PI / 30) - .20 * score_cos(4 * mean_hue - 7 * PI / 20);
    double blue = (mean_hue * (180 / PI) - 275) / 25;
    double rt = -2 * chroma_factor(mean_chroma) * score_sin(PI / 3 * score_exp(-blue * blue));
    double dl = (b[0] - a[0]) / (1 + .015 * light * light / __builtin_sqrt(20 + light * light));
    double dc = (c2 - c1) / (1 + .045 * mean_chroma);
    double dh = 2 * __builtin_sqrt(c1 * c2) * score_sin(delta_hue / 2) /
                (1 + .015 * mean_chroma * t);
    double distance = dl * dl + dc * dc + dh * dh + rt * dc * dh;
    return __builtin_sqrt(distance > 0 ? distance : 0);
}

struct writer {
    char *start, *at, *end;
    int overflow;
};

static void byte(struct writer *w, char value)
{
    if (w->at == w->end) {
        w->overflow = 1;
        return;
    }
    *w->at++ = value;
}

static void text(struct writer *w, const char *value)
{
    while (*value)
        byte(w, *value++);
}

static void number(struct writer *w, int value)
{
    char reversed[6];
    unsigned count = 0;
    if (value < 0) {
        byte(w, '-');
        value = -value;
    }
    do {
        reversed[count++] = '0' + value % 10;
        value /= 10;
    } while (value);
    while (count)
        byte(w, reversed[--count]);
}

static void array(struct writer *w, const uint16_t points[28])
{
    byte(w, '[');
    for (unsigned i = 0; i < 28; ++i) {
        if (i)
            byte(w, ',');
        number(w, points[i]);
    }
    byte(w, ']');
}

static void matrix(struct writer *w, const int16_t codes[9])
{
    byte(w, '[');
    for (unsigned i = 0; i < 9; ++i) {
        if (i)
            byte(w, ',');
        number(w, codes[i]);
    }
    byte(w, ']');
}

static void name(struct writer *w, const char *title)
{
    byte(w, '"');
    for (unsigned i = 0; i < 27 && *title; ++i) {
        unsigned char c = (unsigned char)*title++;
        if (c >= 0xc2 && c <= 0xf4) {
            /* The host replaces a non-ASCII code point with one '?'. Titles
             * from the parser are UTF-8 bytes and may end at its bound. */
            unsigned suffix = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            while (suffix && ((unsigned char)*title & 0xc0) == 0x80) {
                --suffix;
                ++title;
            }
        }
        if (c == '"' || c == '\\')
            byte(w, '\\');
        byte(w, c >= ' ' && c < 127 ? (char)c : '?');
    }
    byte(w, '"');
}

unsigned FM_Lut_encodeRecipe(char out[FM_LUT_CONVERT_RECIPE_BYTES], const char *title,
                             enum lut_input input, const struct FM_LutCandidate *still,
                             const struct FM_LutCandidate *live)
{
    static const char *const inputs[] = { 0, "F-LOG", "LOG C3", "REC.709" };
    static const char *const modes[] = { "hardware", "residual", "still-n" };
    static const char *const colors[] = { "\"red\":", "\"green\":", "\"blue\":" };
    static const unsigned char widths[] = FM_LUT_CURVE_WIDTHS;
    if ((unsigned)input >= sizeof inputs / sizeof *inputs || !inputs[input] ||
        (unsigned)still->mode >= sizeof modes / sizeof *modes ||
        (still->channels != 1 && still->channels != 3) || live->channels != 3)
        return 0;

    struct writer w = {out, out, out + FM_LUT_CONVERT_RECIPE_BYTES - 1, 0};
    text(&w, "{\"name\":");
    name(&w, title);
    text(&w, ",\"input\":\"");
    text(&w, inputs[input]);
    text(&w, "\",\"base\":\"provia\",\"mode\":\"");
    text(&w, modes[still->mode]);
    text(&w, "\",\"matrix\":");
    matrix(&w, still->matrix);
    text(&w, ",\"chroma\":[1024,1024,0,0],\"luma\":{\"bounds\":[0,0,0,0],"
             "\"shift\":[0,0,0,0,0],\"gain\":[256,256,256,256,256]},\"tone_curve\":{");
    for (unsigned c = 0; c < still->channels; ++c) {
        if (c)
            byte(&w, ',');
        text(&w, still->channels == 1 ? "\"combined\":" : colors[c]);
        text(&w, "{\"widths\":[");
        for (unsigned i = 0; i < sizeof widths; ++i) {
            if (i)
                byte(&w, ',');
            number(&w, widths[i]);
        }
        text(&w, "],\"points\":");
        array(&w, still->points[c]);
        byte(&w, '}');
    }
    text(&w, "},\"live\":{\"matrix\":");
    matrix(&w, live->matrix);
    for (unsigned c = 0; c < 3; ++c) {
        byte(&w, ',');
        text(&w, colors[c]);
        array(&w, live->points[c]);
    }
    text(&w, "}}\n");
    *w.at = 0;
    return w.overflow ? 0 : (unsigned)(w.at - w.start);
}

static void little_endian(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        out[i] = (unsigned char)(value >> (i * 8));
}

void FM_Lut_companionHeader(unsigned char out[FM_LUT_CONVERT_HEADER_BYTES],
                             uint32_t recipe_crc, uint32_t nodes_crc)
{
    little_endian(out, 0x314c4d46u);
    little_endian(out + 4, recipe_crc);
    little_endian(out + 8, nodes_crc);
    little_endian(out + 12, FM_LUT_CONVERT_NODES);
}
