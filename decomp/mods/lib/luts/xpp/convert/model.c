#include "fm_lut_convert_model.h"

#include <float.h>
#include <stdint.h>
#include <string.h>

#include "../../include/lut_catalog.h"
#include "x70_checksum.h"
#include "cube.h"
#include "fit.h"
#include "output.h"
#ifdef __arm__
#include "x70mod.h"
#endif
#include "model_data.generated.h"

enum {
    FM_EDGE = 65,
    FM_SHAPER = 16384,
    FM_GRID = 4913,
    FM_TRAIN = 2 * FM_GRID + 1024,
    FM_SCORE = 8192,
    FM_QUANTILE_HEAP = 412,
    FM_BYTES_STEP = 1024,
    FM_QUERY_END = UINT16_MAX,
    FM_CANDIDATES = 5,
    FM_LIVE_RAMP = 4 * FM_LUT_NATIVE_CODES,
};

enum FM_Stage {
    FM_DIAGONAL, FM_SHAPE, FM_NEUTRAL, FM_GRID_QUERY, FM_GRID_READ, FM_GRID_PACK,
    FM_TRAIN_QUERY, FM_TRAIN_READ, FM_TRAIN_LAB, FM_COLOR, FM_LINE_SEARCH,
    FM_MONO_FIT, FM_MONO_ERROR, FM_SCORE_QUERY, FM_SCORE_READ, FM_SCORE_RENDER,
    FM_ENCODE, FM_LIVE_SHAPE, FM_LIVE_NEUTRAL, FM_LIVE_QUERY, FM_LIVE_READ, FM_LIVE_PACK, FM_FINISHED,
};

struct FM_LiveHeader {
    uint32_t magic, recipe_crc, body_crc, node_count;
    int16_t matrix[9];
    uint16_t points[3][FM_LUT_COLOR_POINTS];
    uint16_t padding;
};

_Static_assert(sizeof(struct FM_LiveHeader) == FM_LUT_MODEL_LIVE_HEADER_BYTES, "LVN1 header");

struct FM_FileOutput {
    char recipe[2048];
    unsigned char companion_header[FM_LUT_MODEL_HEADER_BYTES];
    struct FM_LutConvertFiles files;
    struct FM_LiveHeader live;
};

union FM_InputWorkspace {
    struct {
        float shape[FM_SHAPER + 1];
        uint16_t score[FM_SCORE][3];
    } view;
    uint32_t address[FM_TRAIN][3];
};

struct FM_PlaneWorkspace {
    float previous[FM_EDGE * FM_EDGE][3];
    float incoming[2][FM_EDGE][3];
};

union FM_FitWorkspace {
    struct FM_PlaneWorkspace plane;
    struct FM_LutColorFit color;
    struct FM_LutCurveFit curve;
    uint32_t live_nodes[2][FM_GRID];
};

struct FM_LutConvertModel {
    enum FM_Stage stage;
    enum FM_LutConvertResult result;
    unsigned transfer, base, index, edge, offset, progress, monochrome;
    unsigned rows_pending, row_pending, row_green, cube_finished;
    unsigned bytes, byte_at, crc, source_crc;
    int eof;
    const struct FM_LutConvertTables *tables;
    const char *input_bytes;
    char stem[9], title[28];
    struct FM_LutCube cube;
    float diagonal[FM_EDGE][3];
    union FM_InputWorkspace *input;
    float (*samples)[3]; /* Cube coordinates, then interpolated RGB, then Lab. */
    union FM_FitWorkspace *scratch;
    uint16_t next[FM_TRAIN], head[FM_EDGE - 1], row_head[FM_EDGE - 1], query;
    struct FM_LutCandidate candidates[FM_CANDIDATES];
    /* Two grids for the base being fitted, and the first base's chosen grid. */
    uint32_t nodes[3][FM_GRID], *grids[2];
    struct FM_FileOutput outputs[2];
    struct FM_LutColorModel color, trial;
    double direction[90];
    double objective, trial_error, damping, mono_error, mono_best;
    float shape_max;
    unsigned iteration, fraction, ray, mono, fitting;
    int16_t mono_matrix[9];
    uint16_t mono_points[28];
    float heap[FM_QUANTILE_HEAP];
    unsigned heap_count, scored;
    float p95[FM_CANDIDATES], p99[FM_CANDIDATES];
    double live_inverse[3][3];
    double live_quantized[3][17], live_analytic[3][17];
    unsigned live_reachable[3];
};

_Static_assert(sizeof(uint32_t[2][FM_GRID]) <= sizeof(struct FM_PlaneWorkspace),
               "live nodes reuse the cube plane after sampling");
_Static_assert(2 * FM_GRID <= FM_TRAIN, "both live grids fit the sample workspace");
#define FM_MODEL_PART_SIZE(bytes) (((bytes) + 7u) & ~(size_t)7u)
#define FM_MODEL_STATE_BYTES FM_MODEL_PART_SIZE(sizeof(struct FM_LutConvertModel))
#define FM_MODEL_INPUT_BYTES FM_MODEL_PART_SIZE(sizeof(union FM_InputWorkspace))
#define FM_MODEL_SAMPLE_BYTES FM_MODEL_PART_SIZE(sizeof(float[FM_TRAIN][3]))
#define FM_MODEL_SCRATCH_BYTES FM_MODEL_PART_SIZE(sizeof(union FM_FitWorkspace))

_Static_assert(FM_MODEL_STATE_BYTES + FM_MODEL_INPUT_BYTES + FM_MODEL_SAMPLE_BYTES +
               FM_MODEL_SCRATCH_BYTES <= 512 * 1024, "LUT converter workspace");

static double FM_clip(double x, double low, double high)
{
    return x < low ? low : x > high ? high : x;
}

static unsigned FM_round(double x)
{
    return (unsigned)(x + .5);
}

static const short (*FM_basis(const struct FM_LutConvertModel *state))[3]
{
    return state->transfer == LUT_INPUT_FLOG ? FM_lut_flog_gamut : FM_lut_identity;
}

static void FM_matrix(const short basis[3][3], int16_t matrix[9])
{
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned i = 0; i < 3; ++i)
            matrix[3 * c + i] = basis[c][i];
}

static double FM_address(const struct FM_LutAddressChannel *channel, double scene)
{
    unsigned i = 1;
    while (i + 1 < channel->count && scene > channel->scene[i])
        ++i;
    double x = FM_clip(scene, channel->scene[0], channel->scene[channel->count - 1]);
    double native = channel->codes[i - 1] + (channel->codes[i] - channel->codes[i - 1]) *
        (x - channel->scene[i - 1]) / (channel->scene[i] - channel->scene[i - 1]);
    double weight = FM_clip((channel->anchor - scene) / (.5 * channel->anchor), 0, 1);
    return FM_clip(native * (1 + weight * (channel->gain - 1)), 0, 4095);
}

static double FM_neutral(const struct FM_LutAddressChannel *channel, unsigned code)
{
    unsigned previous = 0;
    for (unsigned i = 1; i < channel->count; ++i) {
        if (channel->codes[i] == channel->codes[previous])
            continue;
        if (code <= channel->codes[i]) {
            if (code <= channel->codes[previous])
                return channel->scene[previous];
            return channel->scene[previous] + (channel->scene[i] - channel->scene[previous]) *
                (code - channel->codes[previous]) / (channel->codes[i] - channel->codes[previous]);
        }
        previous = i;
    }
    return channel->scene[previous];
}

static double FM_clipScene(const struct FM_LutConvertModel *state, unsigned c)
{
    const struct FM_LutAddressChannel *channel = &FM_lut_address[state->base][c];
    return channel->scene[channel->count - 1];
}

/* A base with tables for the interaction of the channels. Its channel knots
 * hold the response to equal scene RGB only. */
static int FM_hasTables(const struct FM_LutConvertModel *state)
{
    return FM_lut_tables[state->base][0] != 0;
}

/* Scale-preserving RGB map: the largest channel picks the face, and the nodes
 * are trilinear over its value and the ratios of the next two channels. */
static void FM_face(const struct FM_LutFaceTable *table, const int16_t (*values)[3], const double in[3],
                    double out[3])
{
    double rgb[3], fraction[3];
    unsigned face = 0, lower[3];
    const unsigned count[3] = {table->level_count, table->nodes, table->nodes};
    for (unsigned c = 0; c < 3; ++c) {
        rgb[c] = in[c] > 0 ? in[c] : 0;
        if (rgb[c] > rgb[face])
            face = c;
    }
    double largest = rgb[face] > 0x1p-40 ? rgb[face] : 0x1p-40;
    const double *levels = table->levels;
    lower[0] = 0;
    while (lower[0] + 2 < count[0] && largest >= levels[lower[0] + 1])
        ++lower[0];
    fraction[0] = FM_clip((largest - levels[lower[0]]) / (levels[lower[0] + 1] - levels[lower[0]]), 0, 1);
    for (unsigned k = 1; k < 3; ++k) {
        double position = rgb[(face + k) % 3] / largest * (table->nodes - 1);
        lower[k] = (unsigned)position;
        if (lower[k] > count[k] - 2)
            lower[k] = count[k] - 2;
        fraction[k] = position - lower[k];
    }
    double total[3] = {0};
    for (unsigned corner = 0; corner < 8; ++corner) {
        double weight = 1;
        unsigned at = face;
        for (unsigned k = 0; k < 3; ++k) {
            unsigned upper = corner >> k & 1;
            weight *= upper ? fraction[k] : 1 - fraction[k];
            at = at * count[k] + lower[k] + upper;
        }
        for (unsigned c = 0; c < 3; ++c)
            total[c] += weight * values[at][c];
    }
    for (unsigned c = 0; c < 3; ++c)
        out[c] = total[c] * table->scale * largest;
}

static void FM_tableAddress(const struct FM_LutConvertModel *state, const double scene[3],
                            double address[3])
{
    FM_face(FM_lut_tables[state->base][0], state->tables->scene_to_address[state->base], scene, address);
    for (unsigned c = 0; c < 3; ++c)
        address[c] = FM_clip(address[c], 0, 4095);
}

static void FM_tableScene(const struct FM_LutConvertModel *state, const double address[3],
                          double scene[3])
{
    double clipped[3];
    for (unsigned c = 0; c < 3; ++c)
        clipped[c] = FM_clip(address[c], 0, 4095);
    FM_face(FM_lut_tables[state->base][1], state->tables->address_to_scene[state->base], clipped, scene);
}

static double FM_transfer(unsigned kind, double x)
{
    if (kind == LUT_INPUT_FLOG)
        return x < .00089 ? 8.735631 * x + .092864 :
            .344676 * FM_LutFit_log10(.555556 * x + .009468) + .790453;
    if (kind == LUT_INPUT_LOGC3)
        return x <= .010591 ? 5.367655 * x + .092809 :
            .247190 * FM_LutFit_log10(5.555556 * x + .052272) + .385537;
    return x < .018 ? 4.5 * x : 1.099 * FM_LutFit_pow(x, .45) - .099;
}

static double FM_decodeFlog(double x)
{
    return x < .092864 + 8.735631 * .00089 ? (x - .092864) / 8.735631 :
        (FM_LutFit_pow(10, (x - .790453) / .344676) - .009468) / .555556;
}

static double FM_decode(unsigned kind, double x)
{
    if (kind == LUT_INPUT_FLOG)
        return FM_decodeFlog(x);
    if (kind == LUT_INPUT_LOGC3)
        return x <= 5.367655 * .010591 + .092809 ? (x - .092809) / 5.367655 :
            (FM_LutFit_pow(10, (x - .385537) / .247190) - .052272) / 5.555556;
    return x < 4.5 * .018 ? x / 4.5 : FM_LutFit_pow((x + .099) / 1.099, 1 / .45);
}

static void FM_coordinates(unsigned input, const double scene[3], const short basis[3][3],
                           float out[3])
{
    for (unsigned c = 0; c < 3; ++c) {
        double x = (scene[0] * basis[c][0] + scene[1] * basis[c][1] + scene[2] * basis[c][2]) / 1024;
        out[c] = (float)FM_transfer(input, x < 0 ? 0 : x);
    }
}

static double FM_shape(const struct FM_LutConvertModel *state, double x)
{
    double pos = FM_clip(x, 0, 1) * FM_SHAPER;
    unsigned lo = (unsigned)pos;
    return lo == FM_SHAPER ? state->input->view.shape[lo] :
        state->input->view.shape[lo] + (pos - lo) * (state->input->view.shape[lo + 1] - state->input->view.shape[lo]);
}

static double FM_unshape(const struct FM_LutConvertModel *state, double x)
{
    unsigned lo = 0, hi = FM_SHAPER;
    if (x <= state->input->view.shape[lo])
        return 0;
    if (x >= state->input->view.shape[hi])
        return 1;
    while (hi - lo > 1) {
        unsigned mid = (hi + lo) / 2;
        if (state->input->view.shape[mid] <= x)
            lo = mid;
        else
            hi = mid;
    }
    return (lo + (x - state->input->view.shape[lo]) / (state->input->view.shape[hi] - state->input->view.shape[lo])) / FM_SHAPER;
}

static unsigned FM_lower(float coordinate, unsigned edge, float *fraction)
{
    float position = (float)FM_clip(coordinate, 0, 1) * (float)(edge - 1);
    unsigned lower = (unsigned)position;
    if (lower == edge - 1)
        --lower;
    *fraction = position - (float)lower;
    return lower;
}

static void FM_interpolate(struct FM_LutConvertModel *state, unsigned query)
{
    float *out = state->samples[query];
    float fraction[3];
    unsigned lower[3], axis[3] = {0, 1, 2};
    const unsigned edge = state->edge;
    for (unsigned c = 0; c < 3; ++c)
        lower[c] = FM_lower(out[c], edge, &fraction[c]);
    for (unsigned i = 1; i < 3; ++i)
        for (unsigned j = i; j > 0 && fraction[axis[j]] > fraction[axis[j - 1]]; --j) {
            unsigned swap = axis[j];
            axis[j] = axis[j - 1];
            axis[j - 1] = swap;
        }
    unsigned r = lower[0], g = lower[1], upper_plane = 0;
    const struct FM_PlaneWorkspace *plane = &state->scratch->plane;
    const float *prev = plane->previous[edge * g + r];
    memcpy(out, prev, 3 * sizeof *out);
    for (unsigned i = 0; i < 3; ++i) {
        switch (axis[i]) {
        case 0: ++r; break;
        case 1: ++g; break;
        default: upper_plane = 1; break;
        }
        const float *next = upper_plane ? plane->incoming[g % 2][r] : plane->previous[edge * g + r];
        for (unsigned c = 0; c < 3; ++c)
            out[c] += fraction[axis[i]] * (next[c] - prev[c]);
        prev = next;
    }
    for (unsigned c = 0; c < 3; ++c) {
        if (!(out[c] >= -FLT_MAX && out[c] <= FLT_MAX)) {
            state->result = FM_LUT_CONVERT_DATA;
            return;
        }
        out[c] = (float)FM_clip(out[c], 0, 1);
    }
}

static int FM_row(void *context, unsigned edge, unsigned ordinal, const float rgb[3])
{
    struct FM_LutConvertModel *state = context;
    unsigned plane = edge * edge, b = ordinal / plane;
    unsigned offset = ordinal % plane;
    if (state->stage == FM_DIAGONAL) {
        if (offset == b * (edge + 1))
            memcpy(state->diagonal[b], rgb, sizeof state->diagonal[b]);
        if (FM_clip(rgb[0], 0, 1) != FM_clip(rgb[1], 0, 1) ||
            FM_clip(rgb[0], 0, 1) != FM_clip(rgb[2], 0, 1))
            state->monochrome = 0;
        return 1;
    }
    if (edge != state->edge)
        return 0;
    struct FM_PlaneWorkspace *storage = &state->scratch->plane;
    if (!b) {
        memcpy(storage->previous[offset], rgb, sizeof state->samples[0]);
    } else {
        unsigned g = offset / edge;
        unsigned r = offset % edge;
        memcpy(storage->incoming[g % 2][r], rgb, sizeof state->samples[0]);
        if (r == edge - 1) {
            if (!g) {
                memset(state->row_head, 0xff, sizeof state->row_head);
                state->query = state->head[b - 1];
                state->rows_pending = 1;
            } else {
                state->query = state->row_head[g - 1];
                state->row_green = g;
                state->row_pending = 1;
            }
            return FM_LUT_CUBE_PAUSE;
        }
    }
    return 1;
}

static void FM_startRead(struct FM_LutConvertModel *state, enum FM_Stage stage)
{
    state->stage = stage;
    state->offset = state->bytes = state->byte_at = 0;
    state->rows_pending = state->row_pending = 0;
    state->eof = state->cube_finished = 0;
    state->crc = 0;
    FM_LutCube_init(&state->cube);
}

static void FM_query(struct FM_LutConvertModel *state, unsigned index)
{
    float unused;
    unsigned b = FM_lower(state->samples[index][2], state->edge, &unused);
    state->next[index] = state->head[b];
    state->head[b] = (uint16_t)index;
}

static void FM_beginQuery(struct FM_LutConvertModel *state, enum FM_Stage stage)
{
    memset(state->head, 0xff, sizeof state->head);
    state->stage = stage;
    state->index = 0;
}

static enum FM_LutConvertResult FM_parseError(enum FM_LutCubeError error)
{
    switch (error) {
    case FM_LUT_CUBE_OK: return FM_LUT_CONVERT_WORK;
    case FM_LUT_CUBE_1D: return FM_LUT_CONVERT_1D;
    case FM_LUT_CUBE_DOMAIN: return FM_LUT_CONVERT_DOMAIN;
    case FM_LUT_CUBE_SIZE: return FM_LUT_CONVERT_SIZE;
    default: return FM_LUT_CONVERT_DATA;
    }
}

static void FM_read(struct FM_LutConvertModel *state)
{
    if (state->rows_pending) {
        for (unsigned n = 0; n < 128 && state->query != FM_QUERY_END; ++n) {
            unsigned query = state->query;
            float unused;
            unsigned g = FM_lower(state->samples[query][1], state->edge, &unused);
            state->query = state->next[query];
            state->next[query] = state->row_head[g];
            state->row_head[g] = (uint16_t)query;
        }
        state->rows_pending = state->query != FM_QUERY_END;
        return;
    }
    if (state->row_pending) {
        for (unsigned n = 0; n < 128 && state->query != FM_QUERY_END; ++n) {
            unsigned query = state->query;
            FM_interpolate(state, query);
            if (state->result != FM_LUT_CONVERT_WORK)
                return;
            state->query = state->next[query];
        }
        if (state->query == FM_QUERY_END) {
            /* The previous plane's row g-1 has no remaining queries. Reuse
             * it for the incoming row, keeping g until its own queries run. */
            struct FM_PlaneWorkspace *plane = &state->scratch->plane;
            unsigned g = state->row_green;
            unsigned edge = state->edge;
            memcpy(plane->previous + (g - 1) * edge, plane->incoming[(g - 1) % 2],
                   edge * sizeof plane->previous[0]);
            if (g == edge - 1)
                memcpy(plane->previous + g * edge, plane->incoming[g % 2],
                       edge * sizeof plane->previous[0]);
            state->row_pending = 0;
        }
        return;
    }
    enum FM_LutCubeError error = FM_LUT_CUBE_OK;
    unsigned stop = state->byte_at + FM_BYTES_STEP;
    if (stop > state->bytes)
        stop = state->bytes;
    /* Consume through a row boundary before either incoming row is overwritten. */
    if (state->byte_at < stop) {
        const char *data = state->input_bytes + state->byte_at;
        size_t used;
        error = FM_LutCube_feed_bounded(&state->cube, data, stop - state->byte_at, &used, FM_row, state);
        state->crc = x70_crc32_update(state->crc, data, (unsigned)used);
        state->byte_at += (unsigned)used;
    }
    if (error == FM_LUT_CUBE_OK && !state->rows_pending && !state->row_pending && state->byte_at == state->bytes) {
        if (!state->eof) {
            state->result = FM_LUT_CONVERT_READ;
            return;
        }
        if (!state->cube_finished) {
            error = FM_LutCube_finish(&state->cube, FM_row, state);
            state->cube_finished = 1;
        }
        if (error == FM_LUT_CUBE_OK && !state->rows_pending && !state->row_pending) {
            if (state->stage == FM_DIAGONAL)
                state->source_crc = state->crc;
            else if (state->source_crc != state->crc) {
                state->result = FM_LUT_CONVERT_DATA;
                return;
            }
            switch (state->stage) {
            case FM_DIAGONAL:
                state->edge = state->cube.edge;
                memcpy(state->title, state->cube.title, sizeof state->title);
                state->stage = FM_SHAPE;
                break;
            case FM_GRID_READ: state->stage = FM_GRID_PACK; break;
            case FM_TRAIN_READ: state->stage = FM_TRAIN_LAB; break;
            case FM_LIVE_READ:
                state->base = 0;
                state->stage = FM_LIVE_PACK;
                break;
            default: state->stage = FM_SCORE_RENDER; break;
            }
            state->index = 0;
        }
    }
    state->result = FM_parseError(error);
}

static void FM_buildShape(struct FM_LutConvertModel *state)
{
    unsigned stop = state->index + 128;
    if (stop > FM_SHAPER + 1)
        stop = FM_SHAPER + 1;
    for (; state->index < stop; ++state->index) {
        unsigned i = state->index;
        float phase;
        unsigned lower = FM_lower((float)i / FM_SHAPER, state->edge, &phase);
        float y = 0;
        for (unsigned c = 0; c < 3; ++c) {
            float lo = state->diagonal[lower][c], hi = state->diagonal[lower + 1][c];
            float value = lo + phase * (hi - lo);
            if (!(value >= -FLT_MAX && value <= FLT_MAX)) {
                state->result = FM_LUT_CONVERT_DATA;
                return;
            }
            y += FM_lut_luma[c] * (float)FM_clip(value, 0, 1);
        }
        if (y > state->shape_max)
            state->shape_max = y;
        /* A Rec.709-input look reaches white early: a larger share of the input coordinate keeps its
           highlight colours apart in the residual grid (tools/prepare_model.py SHAPER_WEIGHTS). */
        state->input->view.shape[i] = state->transfer == LUT_INPUT_REC709 ?
            (float)(.5 * state->shape_max + .5 * i / FM_SHAPER) :
            (float)(.95 * state->shape_max + .05 * i / FM_SHAPER);
    }
}

static void FM_grid(unsigned index, float rgb[3])
{
    for (unsigned c = 0; c < 3; ++c) {
        rgb[c] = FM_lut_curve_knots[index % 17];
        index /= 17;
    }
}

static unsigned FM_curveLower(const uint16_t *points, double code)
{
    unsigned lo = 0, hi = FM_LUT_NATIVE_CODES;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (FM_LutFit_curveCode(mid, points) < code)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static double FM_curveInverse(const uint16_t *points, double code)
{
    unsigned hi = FM_curveLower(points, code);
    unsigned level = FM_LutFit_curveCode(hi, points);
    double middle = (hi + FM_curveLower(points, level + 1) - 1) * .5;
    if (!hi || code == level)
        return middle;
    unsigned lower_level = FM_LutFit_curveCode(hi - 1, points);
    double lower_middle = (FM_curveLower(points, lower_level) + hi - 1) * .5;
    return lower_middle + (middle - lower_middle) * (code - lower_level) / (level - lower_level);
}

/* Invert the matrix, and the quantized curves at the grid knots. A knot at or
 * above a curve's endpoint gets the endpoint's address. */
static int FM_inverseSetup(struct FM_LutConvertModel *state, const int16_t matrix[9],
                           const uint16_t points[3][FM_LUT_COLOR_POINTS])
{
    double determinant = 0;
    for (unsigned r = 0; r < 3; ++r) {
        unsigned i = (r + 1) % 3, j = (r + 2) % 3;
        for (unsigned c = 0; c < 3; ++c) {
            unsigned k = (c + 1) % 3, l = (c + 2) % 3;
            state->live_inverse[c][r] = matrix[3 * i + k] * matrix[3 * j + l] -
                                        matrix[3 * i + l] * matrix[3 * j + k];
        }
        determinant += matrix[r] * state->live_inverse[r][0];
    }
    if (determinant == 0)
        return 0;
    double scale = 1024 / determinant;
    for (unsigned c = 0; c < 3; ++c) {
        for (unsigned k = 0; k < 3; ++k)
            state->live_inverse[c][k] *= scale;
        unsigned limit = FM_LutFit_curveCode(FM_LUT_NATIVE_CODES - 1, points[c]);
        state->live_reachable[c] = 17;
        for (unsigned k = 0; k < 17; ++k) {
            double code = FM_lut_curve_knots[k] * FM_LUT_MAX_Y;
            if (code >= limit && state->live_reachable[c] == 17)
                state->live_reachable[c] = k;
            state->live_quantized[c][k] = FM_curveInverse(points[c], code < limit ? code : limit);
        }
    }
    return 1;
}

static void FM_unmix(const struct FM_LutConvertModel *state, const double table[3][17],
                     unsigned index, double out[3])
{
    unsigned k[3] = {index % 17, index / 17 % 17, index / (17 * 17)};
    for (unsigned c = 0; c < 3; ++c) {
        const double *inverse = state->live_inverse[c];
        out[c] = inverse[0] * table[0][k[0]] + inverse[1] * table[1][k[1]] +
                 inverse[2] * table[2][k[2]];
    }
}

static void FM_gridQuery(struct FM_LutConvertModel *state, unsigned i)
{
    float grid[3];
    double scene[3];
    if (FM_hasTables(state)) {
        const struct FM_LutCandidate *candidate = &state->candidates[2 + i / FM_GRID];
        if (i % FM_GRID == 0 && !FM_inverseSetup(state, candidate->matrix, candidate->points)) {
            state->result = FM_LUT_CONVERT_FIT_ERROR;
            return;
        }
        double address[3];
        FM_unmix(state, state->live_quantized, i % FM_GRID, address);
        FM_tableScene(state, address, scene);
        FM_coordinates(state->transfer, scene, FM_basis(state), state->samples[i]);
        FM_query(state, i);
        return;
    }
    FM_grid(i % FM_GRID, grid);
    for (unsigned c = 0; c < 3; ++c) {
        scene[c] = FM_unshape(state, grid[c]);
        if (i >= FM_GRID)
            scene[c] = FM_decodeFlog(scene[c]);
    }
    if (i < FM_GRID) {
        for (unsigned c = 0; c < 3; ++c)
            state->samples[i][c] = (float)scene[c];
    } else {
        FM_coordinates(state->transfer, scene, FM_basis(state), state->samples[i]);
    }
    FM_query(state, i);
}

static void FM_sampleQuery(struct FM_LutConvertModel *state, unsigned i, int scoring)
{
    const unsigned axis = scoring ? 16 : 17;
    const unsigned broad = axis * axis * axis;
    const unsigned tinted = scoring ? 2048 : FM_GRID;
    double clip[3];
    for (unsigned c = 0; c < 3; ++c)
        clip[c] = FM_clipScene(state, c);
    double max = clip[0] > clip[1] ? clip[0] : clip[1];
    double min = clip[0] < clip[1] ? clip[0] : clip[1];
    if (clip[2] > max) max = clip[2];
    if (clip[2] < min) min = clip[2];
    double scene[3], clipped[3], address[3];
    unsigned grid_index = i;
    for (unsigned c = 0; c < 3; ++c) {
        if (i < broad) {
            unsigned digit = grid_index % axis;
            scene[c] = clip[c] * (scoring ? FM_lut_score_axis[axis - 1 - digit] : FM_lut_train_axis[digit]);
            grid_index /= axis;
        } else if (i < broad + tinted) {
            unsigned row = i - broad;
            scene[c] = scoring ? state->tables->score_tint[row][c] * (max / FM_LUT_SCORE_TINT_SCALE) :
                state->tables->train_tint[row][c] * (min / FM_LUT_TRAIN_TINT_SCALE);
        } else {
            scene[c] = (i - broad - tinted) * max / (scoring ? 2047 : 1023);
        }
        clipped[c] = FM_clip(scene[c], 0, clip[c]);
        if (!FM_hasTables(state))
            address[c] = FM_address(&FM_lut_address[state->base][c], scoring ? scene[c] : clipped[c]);
    }
    if (FM_hasTables(state)) {
        /* Many samples are no colors the sensor records. Use the scene that
         * reaches the same address. */
        FM_tableAddress(state, scoring ? scene : clipped, address);
        FM_tableScene(state, address, clipped);
    }
    for (unsigned c = 0; c < 3; ++c) {
        if (scoring)
            state->input->view.score[i][c] = (uint16_t)FM_round(address[c]);
        else
            state->input->address[i][c] = (uint32_t)(address[c] * (UINT32_MAX / 4095.0) + .5);
    }
    FM_coordinates(state->transfer, clipped, FM_basis(state), state->samples[i]);
    FM_query(state, i);
}

static unsigned FM_mixed(const uint16_t address[3], const int16_t matrix[9], unsigned c)
{
    const int16_t *row = matrix + 3 * c;
    int total = address[0] * row[0] + address[1] * row[1] + address[2] * row[2] + 512;
    return total <= 0 ? 0 : (unsigned)FM_clip(total / 1024, 0, 4095);
}

static void FM_initBase(struct FM_LutConvertModel *state)
{
    state->stage = FM_NEUTRAL;
    state->index = state->ray = state->fitting = state->heap_count = state->scored = 0;
    memset(&state->scratch->curve, 0, sizeof state->scratch->curve);
    struct FM_LutCandidate *c = state->candidates;
    memset(c, 0, sizeof state->candidates);
    c[0].mode = FM_LUT_HARDWARE;
    c[0].channels = 3;
    c[1].mode = FM_LUT_RESIDUAL;
    c[1].channels = 1;
    c[1].nodes = state->grids[0];
    c[2].mode = FM_LUT_STILL_N;
    c[2].channels = 3;
    c[2].nodes = state->grids[0];
    c[3].mode = FM_LUT_STILL_N;
    c[3].channels = 3;
    c[3].nodes = state->grids[1];
    c[4].mode = FM_LUT_HARDWARE;
    c[4].channels = 1;
    FM_matrix(FM_basis(state), c[1].matrix);
    FM_matrix(FM_basis(state), c[2].matrix);
    FM_matrix(FM_lut_identity, c[3].matrix);
}

static void FM_neutralStep(struct FM_LutConvertModel *state)
{
    const unsigned fitting = state->ray;
    struct FM_LutCandidate *candidate = &state->candidates[fitting == 0 ? 1 : fitting <= 3 ? 2 : 3];
    unsigned channel = fitting == 0 ? 0 : (fitting - 1) % 3;
    unsigned count = fitting == 0 ? 3 * 4096 : 4096;
    if (state->index < count) {
        for (unsigned n = 0; n < 128 && state->index < count; ++n, ++state->index) {
            unsigned c = fitting == 0 ? state->index / 4096 : channel;
            double level = FM_neutral(&FM_lut_address[state->base][c], state->index % 4096);
            const short (*basis)[3] = fitting <= 3 ? FM_basis(state) : FM_lut_identity;
            uint16_t address[3];
            double scene[3];
            float coordinate[3];
            for (unsigned k = 0; k < 3; ++k) {
                address[k] = (uint16_t)FM_round(FM_address(&FM_lut_address[state->base][k], level));
                scene[k] = FM_clip(level, 0, FM_clipScene(state, k));
            }
            FM_coordinates(state->transfer, scene, basis, coordinate);
            FM_LutFit_curveRow(&state->scratch->curve, FM_mixed(address, candidate->matrix, c),
                               FM_shape(state, coordinate[c]));
        }
        if (state->index == count)
            FM_LutFit_curveBegin(&state->scratch->curve);
        return;
    }
    int solved = FM_LutFit_curveSolve(&state->scratch->curve, candidate->points[channel]);
    if (solved < 0) {
        state->result = FM_LUT_CONVERT_FIT_ERROR;
        return;
    }
    if (!solved)
        return;
    unsigned rays = state->transfer == LUT_INPUT_FLOG ? 7 : 4;
    if (++state->ray == rays) {
        FM_beginQuery(state, FM_GRID_QUERY);
    } else {
        memset(&state->scratch->curve, 0, sizeof state->scratch->curve);
        state->index = 0;
    }
}

static void FM_toLab(float sample[3])
{
    double rgb[3] = {sample[0], sample[1], sample[2]}, lab[3];
    FM_LutFit_lab(rgb, lab);
    for (unsigned c = 0; c < 3; ++c)
        sample[c] = (float)lab[c];
}

static void FM_addressNormalized(const uint32_t input[3], double out[3])
{
    for (unsigned c = 0; c < 3; ++c)
        out[c] = input[c] * (1.0 / UINT32_MAX);
}

static int FM_candidateExists(const struct FM_LutConvertModel *state, unsigned i)
{
    switch (i) {
    case 1: return !FM_hasTables(state);
    case 3: return state->transfer == LUT_INPUT_FLOG;
    case 4: return state->monochrome && !FM_hasTables(state);
    default: return 1;
    }
}

static void FM_startIteration(struct FM_LutConvertModel *state)
{
    memset(&state->scratch->color, 0, sizeof state->scratch->color);
    state->stage = FM_COLOR;
    state->objective = 0;
    state->index = 0;
}

static void FM_startMono(struct FM_LutConvertModel *state)
{
    /* The host tries red weights .64, .72, .80, .88, and .96. */
    double red = .64 + .08 * state->mono;
    int16_t r = (int16_t)FM_round(red * 1024), b = (int16_t)FM_round((1 - red) * (1024.0 / 6));
    for (unsigned c = 0; c < 3; ++c) {
        state->mono_matrix[3 * c] = r;
        state->mono_matrix[3 * c + 1] = (int16_t)(1024 - r - b);
        state->mono_matrix[3 * c + 2] = b;
    }
    memset(&state->scratch->curve, 0, sizeof state->scratch->curve);
    state->stage = FM_MONO_FIT;
    state->index = 0;
}

static void FM_advanceIteration(struct FM_LutConvertModel *state)
{
    if (++state->iteration >= FM_LUT_FIT_STEPS) {
        if (state->color.channels == 1) {
            FM_LutFit_colorExpand(&state->color);
            state->damping = .001;
            state->iteration = 0;
        } else {
            struct FM_LutCandidate *v2 = &state->candidates[0];
            FM_LutFit_colorQuantize(&state->color, v2->matrix, v2->points);
            if (FM_candidateExists(state, 4)) {
                state->mono = 0;
                state->mono_best = 1e30;
                FM_startMono(state);
            } else {
                FM_beginQuery(state, FM_SCORE_QUERY);
            }
            return;
        }
    }
    FM_startIteration(state);
}

static void FM_beginTrial(struct FM_LutConvertModel *state)
{
    while (state->fraction < 5) {
        if (FM_LutFit_colorProject(&state->trial, &state->color, state->direction,
                                    1.0 / (1u << state->fraction))) {
            state->stage = FM_LINE_SEARCH;
            state->index = 0;
            state->trial_error = 0;
            return;
        }
        ++state->fraction;
    }
    state->damping *= 5;
    FM_advanceIteration(state);
}

static void FM_colorStep(struct FM_LutConvertModel *state)
{
    for (unsigned j = 0; j < 20 && state->index < FM_TRAIN; ++j, ++state->index) {
        unsigned i = state->index;
        double address[3];
        FM_addressNormalized(state->input->address[i], address);
        const float *sample = state->samples[i];
        double target[3] = {sample[0], sample[1], sample[2]};
        state->objective += FM_LutFit_colorRow(&state->scratch->color, &state->color, address, target);
    }
    if (state->index == FM_TRAIN) {
        if (!FM_LutFit_colorSolve(&state->scratch->color, &state->color, state->damping,
                                   state->direction)) {
            state->result = FM_LUT_CONVERT_FIT_ERROR;
            return;
        }
        state->fraction = 0;
        FM_beginTrial(state);
    }
}

static void FM_lineStep(struct FM_LutConvertModel *state)
{
    for (unsigned j = 0; j < 96 && state->index < FM_TRAIN; ++j, ++state->index) {
        unsigned i = state->index;
        double address[3], rgb[3], lab[3];
        FM_addressNormalized(state->input->address[i], address);
        FM_LutFit_colorRender(&state->trial, address, rgb);
        FM_LutFit_lab(rgb, lab);
        for (unsigned c = 0; c < 3; ++c) {
            double e = lab[c] - state->samples[i][c];
            state->trial_error += e * e;
        }
    }
    if (state->index == FM_TRAIN) {
        if (state->trial_error < state->objective) {
            state->color = state->trial;
            if (state->damping > .001)
                state->damping = FM_clip(.7 * state->damping, .001, state->damping);
            FM_advanceIteration(state);
        } else {
            ++state->fraction;
            FM_beginTrial(state);
        }
    }
}

static void FM_monoStep(struct FM_LutConvertModel *state)
{
    int compare = state->stage == FM_MONO_ERROR;
    for (unsigned j = 0; j < 128 && state->index < FM_TRAIN; ++j, ++state->index) {
        unsigned i = state->index;
        uint16_t address[3];
        for (unsigned c = 0; c < 3; ++c)
            address[c] = (uint16_t)FM_round(state->input->address[i][c] * (4095.0 / UINT32_MAX));
        unsigned code = FM_mixed(address, state->mono_matrix, 0);
        /* For mono only, the Lab L component encodes its original sRGB gray. */
        double l = (state->samples[i][0] + 16) / 116;
        double linear = l > 6.0 / 29 ? l * l * l : (l - 4.0 / 29) * (108.0 / 841);
        double target = linear <= .0031308 ? 12.92 * linear :
            1.055 * FM_LutFit_pow(linear, 1.0 / 2.4) - .055;
        if (compare) {
            double e = FM_LutFit_curveCode(code, state->mono_points) / 16383.0 - target;
            state->mono_error += e * e;
        } else {
            FM_LutFit_curveRow(&state->scratch->curve, code, (float)target);
        }
    }
    if (state->index != FM_TRAIN)
        return;
    if (!compare) {
        if (!state->fitting) {
            FM_LutFit_curveBegin(&state->scratch->curve);
            state->fitting = 1;
        }
        int solved = FM_LutFit_curveSolve(&state->scratch->curve, state->mono_points);
        if (solved < 0)
            state->result = FM_LUT_CONVERT_FIT_ERROR;
        if (solved <= 0)
            return;
        state->fitting = 0;
        state->stage = FM_MONO_ERROR;
        state->mono_error = 0;
        state->index = 0;
        return;
    }
    if (state->mono_error < state->mono_best) {
        struct FM_LutCandidate *mono = &state->candidates[4];
        state->mono_best = state->mono_error;
        memcpy(mono->matrix, state->mono_matrix, sizeof state->mono_matrix);
        memcpy(mono->points[0], state->mono_points, sizeof state->mono_points);
    }
    if (++state->mono < 5)
        FM_startMono(state);
    else
        FM_beginQuery(state, FM_SCORE_QUERY);
}

static void FM_heapDown(float *heap, unsigned count, float value)
{
    unsigned at = 0;
    while (2 * at + 1 < count) {
        unsigned child = 2 * at + 1;
        if (child + 1 < count && heap[child + 1] < heap[child])
            ++child;
        if (value <= heap[child])
            break;
        heap[at] = heap[child];
        at = child;
    }
    heap[at] = value;
}

static void FM_heapAdd(struct FM_LutConvertModel *state, float value)
{
    float *heap = state->heap;
    if (state->heap_count == FM_QUANTILE_HEAP) {
        if (value > heap[0])
            FM_heapDown(heap, state->heap_count, value);
        return;
    }
    unsigned at = state->heap_count++;
    while (at && heap[(at - 1) / 2] > value) {
        heap[at] = heap[(at - 1) / 2];
        at = (at - 1) / 2;
    }
    heap[at] = value;
}

static float FM_heapQuantile(struct FM_LutConvertModel *state, unsigned percentile)
{
    unsigned numerator = (FM_SCORE - 1) * percentile;
    unsigned count = FM_SCORE - numerator / 100;
    while (state->heap_count > count) {
        --state->heap_count;
        FM_heapDown(state->heap, state->heap_count, state->heap[state->heap_count]);
    }
    float lo = state->heap[0];
    --state->heap_count;
    FM_heapDown(state->heap, state->heap_count, state->heap[state->heap_count]);
    return lo + (state->heap[0] - lo) * (numerator % 100) / 100.0f;
}

static void FM_score(struct FM_LutConvertModel *state)
{
    unsigned which = state->scored;
    for (unsigned j = 0; j < 64 && state->index < FM_SCORE; ++j, ++state->index) {
        unsigned i = state->index;
        if (!which)
            FM_toLab(state->samples[i]);
        const float *sample = state->samples[i];
        double target[3] = {sample[0], sample[1], sample[2]}, rgb[3], lab[3];
        FM_Lut_render(&state->candidates[which], state->input->view.score[i], rgb);
        FM_LutFit_lab(rgb, lab);
        FM_heapAdd(state, (float)FM_Lut_deltaE(target, lab));
    }
    if (state->index == FM_SCORE) {
        state->p95[which] = FM_heapQuantile(state, 95);
        state->p99[which] = FM_heapQuantile(state, 99);
        do {
            ++state->scored;
        } while (state->scored < FM_CANDIDATES && !FM_candidateExists(state, state->scored));
        state->heap_count = state->index = 0;
        if (state->scored == FM_CANDIDATES)
            state->stage = FM_ENCODE;
    }
}

static double FM_rampScene(const struct FM_LutAddressChannel *channel, unsigned sample)
{
    return (double)sample / (FM_LIVE_RAMP - 1) * channel->scene[channel->count - 1];
}

static unsigned FM_rampLower(const struct FM_LutAddressChannel *channel, double code)
{
    unsigned lo = 0, hi = FM_LIVE_RAMP - 1;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (FM_address(channel, FM_rampScene(channel, mid)) < code)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

/* Match the host's sampled address inverse, using the first scene at each
 * distinct address (including the first sample on a saturated plateau). */
static double FM_liveScene(const struct FM_LutAddressChannel *channel, double code)
{
    unsigned upper = FM_rampLower(channel, code);
    double hi = FM_rampScene(channel, upper);
    double hi_code = FM_address(channel, hi);
    if (!upper || code == hi_code)
        return hi;
    if (code > hi_code)
        return FM_rampScene(channel, FM_rampLower(channel, hi_code));
    double lo = FM_rampScene(channel, upper - 1);
    double lo_code = FM_address(channel, lo);
    if (upper > 1 && FM_address(channel, FM_rampScene(channel, upper - 2)) == lo_code)
        lo = FM_rampScene(channel, FM_rampLower(channel, lo_code));
    return lo + (hi - lo) * (code - lo_code) / (hi_code - lo_code);
}

static int FM_liveSetup(struct FM_LutConvertModel *state)
{
    const struct FM_LiveHeader *live = &state->outputs[state->base].live;
    if (!FM_inverseSetup(state, live->matrix, live->points))
        return 0;
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned k = 0; k < 17; ++k) {
            double x = FM_decode(state->transfer, FM_unshape(state, FM_lut_curve_knots[k]));
            state->live_analytic[c][k] = x < 0 ? 0 : x;
        }
    return 1;
}

static void FM_liveNeutral(struct FM_LutConvertModel *state)
{
    struct FM_LutCurveFit *curve = &state->scratch->curve;
    struct FM_LiveHeader *live = &state->outputs[state->base].live;
    const struct FM_LutAddressChannel *channels = FM_lut_address[state->base];
    unsigned c = state->ray;
    if (state->index < FM_LUT_NATIVE_CODES) {
        for (unsigned n = 0; n < 32 && state->index < FM_LUT_NATIVE_CODES; ++n, ++state->index) {
            double neutral = FM_liveScene(&channels[c], state->index);
            uint16_t address[3];
            double scene[3];
            float coordinates[3];
            for (unsigned k = 0; k < 3; ++k) {
                address[k] = (uint16_t)FM_round(FM_address(&channels[k], neutral));
                scene[k] = FM_clip(neutral, 0, FM_clipScene(state, k));
            }
            FM_coordinates(state->transfer, scene, (const short (*)[3])live->matrix, coordinates);
            FM_LutFit_curveRow(curve, FM_mixed(address, live->matrix, c), FM_shape(state, coordinates[c]));
        }
        if (state->index == FM_LUT_NATIVE_CODES)
            FM_LutFit_curveBegin(curve);
        return;
    }
    int solved = FM_LutFit_curveSolve(curve, live->points[c]);
    if (solved < 0) {
        state->result = FM_LUT_CONVERT_FIT_ERROR;
    } else if (solved) {
        if (++state->ray == 3) {
            if (!FM_liveSetup(state))
                state->result = FM_LUT_CONVERT_FIT_ERROR;
            state->stage = FM_LIVE_QUERY;
        } else {
            memset(curve, 0, sizeof *curve);
        }
        state->index = 0;
    }
}

static void FM_liveStart(struct FM_LutConvertModel *state, unsigned base)
{
    state->base = base;
    state->index = state->ray = 0;
    state->stage = FM_LIVE_NEUTRAL;
    memset(&state->scratch->curve, 0, sizeof state->scratch->curve);
}

static void FM_liveQuery(struct FM_LutConvertModel *state)
{
    for (unsigned n = 0; n < 32 && state->index < FM_GRID; ++n, ++state->index) {
        unsigned i = state->index;
        unsigned k[3] = {i % 17, i / 17 % 17, i / (17 * 17)};
        int analytic = !FM_hasTables(state) && (k[0] >= state->live_reachable[0] ||
                                                k[1] >= state->live_reachable[1] ||
                                                k[2] >= state->live_reachable[2]);
        double scene[3];
        FM_unmix(state, analytic ? state->live_analytic : state->live_quantized, i, scene);
        if (FM_hasTables(state)) {
            FM_tableScene(state, scene, scene);
        } else if (!analytic) {
            for (unsigned c = 0; c < 3; ++c)
                scene[c] = FM_liveScene(&FM_lut_address[state->base][c], scene[c]);
        }
        unsigned query = state->base * FM_GRID + i;
        FM_coordinates(state->transfer, scene, FM_basis(state), state->samples[query]);
        FM_query(state, query);
    }
    if (state->index == FM_GRID) {
        if (state->base)
            FM_startRead(state, FM_LIVE_READ);
        else
            FM_liveStart(state, 1);
    }
}

static void FM_livePack(struct FM_LutConvertModel *state)
{
    struct FM_FileOutput *out = &state->outputs[state->base];
    uint32_t *nodes = state->scratch->live_nodes[state->base];
    unsigned start = state->index;
    for (unsigned n = 0; n < 128 && state->index < FM_GRID; ++n, ++state->index) {
        unsigned i = state->index;
        float grid[3];
        FM_grid(i, grid);
        nodes[i] = FM_Lut_packResidual(state->samples[state->base * FM_GRID + i], grid);
    }
    if (!start)
        state->crc = x70_crc32((const unsigned char *)&out->live + FM_LUT_MODEL_HEADER_BYTES,
                              sizeof out->live - FM_LUT_MODEL_HEADER_BYTES);
    out->live.body_crc = state->crc = x70_crc32_update(
        state->crc, nodes + start, (state->index - start) * sizeof *nodes);
    if (state->index == FM_GRID) {
        out->files.live_header = &out->live;
        out->files.live_nodes = nodes;
        state->index = 0;
        if (!state->base) {
            state->base = 1;
            return;
        }
        state->stage = FM_FINISHED;
        state->progress = 100;
        state->result = FM_LUT_CONVERT_DONE;
    }
}

static void FM_encode(struct FM_LutConvertModel *state)
{
    float best_tail = state->p99[0];
    for (unsigned i = 1; i < FM_CANDIDATES; ++i)
        if (FM_candidateExists(state, i) && state->p99[i] < best_tail)
            best_tail = state->p99[i];
    float limit = best_tail + (best_tail * .15f > .5f ? best_tail * .15f : .5f);
    unsigned best = FM_CANDIDATES;
    for (unsigned i = 0; i < FM_CANDIDATES; ++i)
        if (FM_candidateExists(state, i) && state->p99[i] <= limit &&
            (best == FM_CANDIDATES || state->p95[i] < state->p95[best]))
            best = i;
    if (state->p99[0] <= limit && state->p95[0] <= state->p95[best] + .15f)
        best = 0;
    /* A candidate whose typical error is far lower may lose only on a synthetic tail near clip; the mean of
       p95 and p99 then decides. */
    unsigned balanced = best;
    for (unsigned i = 0; i < FM_CANDIDATES; ++i)
        if (FM_candidateExists(state, i) &&
            state->p95[i] + state->p99[i] < state->p95[balanced] + state->p99[balanced])
            balanced = i;
    best = balanced;
    const struct FM_LutCandidate *candidate = &state->candidates[best];
    struct FM_FileOutput *out = &state->outputs[state->base];
    unsigned recipe_bytes = FM_Lut_encodeRecipe(out->recipe, state->title[0] ? state->title : state->stem,
                                                state->transfer, candidate, &state->candidates[0]);
    if (!recipe_bytes) {
        state->result = FM_LUT_CONVERT_FIT_ERROR;
        return;
    }
    uint32_t recipe_crc = x70_crc32(out->recipe, recipe_bytes);
    unsigned companion_bytes = 0;
    if (candidate->nodes) {
        FM_Lut_companionHeader(out->companion_header, recipe_crc,
                               x70_crc32(candidate->nodes, sizeof state->nodes[0]));
        companion_bytes = sizeof out->companion_header + sizeof state->nodes[0];
    }
    out->files = (struct FM_LutConvertFiles){
        out->recipe, recipe_bytes, out->companion_header, candidate->nodes, companion_bytes,
        best, state->p95[best], state->p99[best],
        NULL, NULL,
    };
    out->live = (struct FM_LiveHeader){.magic = 0x314e564cu, .recipe_crc = recipe_crc, .node_count = FM_GRID};
    memcpy(out->live.matrix, state->candidates[0].matrix, sizeof out->live.matrix);
    if (state->base) {
        memset(state->head, 0xff, sizeof state->head);
        state->base = 0;
        state->stage = FM_LIVE_SHAPE;
        state->index = 0;
        state->shape_max = 0;
    } else {
        /* Keep the chosen grid for the first base's file. */
        if (candidate->nodes)
            state->grids[candidate->nodes == state->grids[1]] = state->nodes[2];
        state->base = 1;
        state->stage = FM_SHAPE;
        state->shape_max = 0;
        state->index = 0;
    }
}

size_t FM_LutConvertModel_partSize(enum FM_LutModelPart part)
{
    static const size_t sizes[] = {
        FM_MODEL_STATE_BYTES, FM_MODEL_INPUT_BYTES, FM_MODEL_SAMPLE_BYTES, FM_MODEL_SCRATCH_BYTES,
    };
    return sizes[part];
}

size_t FM_LutConvertModel_size(void)
{
    return FM_MODEL_STATE_BYTES + FM_MODEL_INPUT_BYTES + FM_MODEL_SAMPLE_BYTES + FM_MODEL_SCRATCH_BYTES;
}

struct FM_LutConvertModel *FM_LutConvertModel_begin(void *storage, const struct FM_LutConvertTables *tables,
                                                    unsigned input, const char *stem)
{
    void *parts[FM_LUT_MODEL_PARTS];
    unsigned char *next = storage;
    for (unsigned i = 0; i < FM_LUT_MODEL_PARTS; ++i) {
        parts[i] = next;
        next += FM_LutConvertModel_partSize((enum FM_LutModelPart)i);
    }
    return FM_LutConvertModel_beginParts(parts, tables, input, stem);
}

struct FM_LutConvertModel *FM_LutConvertModel_beginParts(void *const parts[FM_LUT_MODEL_PARTS],
                                                         const struct FM_LutConvertTables *tables,
                                                         unsigned input, const char *stem)
{
    struct FM_LutConvertModel *state = parts[FM_LUT_MODEL_STATE];
    memset(state, 0, offsetof(struct FM_LutConvertModel, diagonal));
    state->input = parts[FM_LUT_MODEL_INPUT];
    state->samples = parts[FM_LUT_MODEL_SAMPLES];
    state->scratch = parts[FM_LUT_MODEL_SCRATCH];
    state->grids[0] = state->nodes[0];
    state->grids[1] = state->nodes[1];
    state->tables = tables;
    state->transfer = input;
    state->monochrome = 1;
    state->shape_max = 0;
    size_t i = 0;
    while (i + 1 < sizeof state->stem && stem[i]) {
        state->stem[i] = stem[i];
        ++i;
    }
    state->stem[i] = 0;
    FM_startRead(state, FM_DIAGONAL);
    return state;
}

enum FM_LutConvertResult FM_LutConvertModel_step(struct FM_LutConvertModel *state)
{
    if (state->result != FM_LUT_CONVERT_WORK)
        return state->result;
    unsigned count, stop;
    switch (state->stage) {
    case FM_DIAGONAL:
    case FM_GRID_READ:
    case FM_TRAIN_READ:
    case FM_SCORE_READ:
    case FM_LIVE_READ:
        FM_read(state);
        break;
    case FM_SHAPE:
        FM_buildShape(state);
        if (state->index == FM_SHAPER + 1) {
            state->shape_max = 0;
            FM_initBase(state);
        }
        break;
    case FM_NEUTRAL:
        FM_neutralStep(state);
        break;
    case FM_GRID_QUERY:
    case FM_TRAIN_QUERY:
    case FM_SCORE_QUERY:
        count = state->stage == FM_GRID_QUERY ? FM_GRID * (state->transfer == LUT_INPUT_FLOG ? 2 : 1) :
            state->stage == FM_SCORE_QUERY ? FM_SCORE : FM_TRAIN;
        stop = state->index + 64;
        if (stop > count) stop = count;
        for (; state->index < stop; ++state->index) {
            if (state->stage == FM_GRID_QUERY)
                FM_gridQuery(state, state->index);
            else
                FM_sampleQuery(state, state->index, state->stage == FM_SCORE_QUERY);
        }
        if (state->index == count && state->result == FM_LUT_CONVERT_WORK)
            FM_startRead(state, (enum FM_Stage)(state->stage + 1));
        break;
    case FM_GRID_PACK:
        count = FM_GRID * (state->transfer == LUT_INPUT_FLOG ? 2 : 1);
        for (unsigned n = 0; n < 128 && state->index < count; ++n, ++state->index) {
            unsigned i = state->index;
            float grid[3];
            FM_grid(i % FM_GRID, grid);
            state->grids[i / FM_GRID][i % FM_GRID] = FM_Lut_packResidual(state->samples[i], grid);
        }
        if (state->index == count)
            FM_beginQuery(state, FM_TRAIN_QUERY);
        break;
    case FM_TRAIN_LAB:
        for (unsigned n = 0; n < 128 && state->index < FM_TRAIN; ++n, ++state->index)
            FM_toLab(state->samples[state->index]);
        if (state->index == FM_TRAIN) {
            FM_LutFit_colorInit(&state->color, state->candidates[1].matrix, state->candidates[1].points[0]);
            state->damping = .001;
            state->iteration = 0;
            FM_startIteration(state);
        }
        break;
    case FM_COLOR: FM_colorStep(state); break;
    case FM_LINE_SEARCH: FM_lineStep(state); break;
    case FM_MONO_FIT:
    case FM_MONO_ERROR:
        FM_monoStep(state);
        break;
    case FM_SCORE_RENDER: FM_score(state); break;
    case FM_ENCODE: FM_encode(state); break;
    case FM_LIVE_SHAPE:
        FM_buildShape(state);
        if (state->index == FM_SHAPER + 1)
            FM_liveStart(state, 0);
        break;
    case FM_LIVE_NEUTRAL: FM_liveNeutral(state); break;
    case FM_LIVE_QUERY: FM_liveQuery(state); break;
    case FM_LIVE_PACK: FM_livePack(state); break;
    case FM_FINISHED: return FM_LUT_CONVERT_DONE;
    }
    static const unsigned char stage_progress[] = {
        0, 2, 4, 6, 8, 10, 11, 12, 14, 15, 15, 38, 39, 40, 41, 42, 44,
    };
    unsigned progress = state->stage < FM_LIVE_SHAPE ?
        45 * state->base + stage_progress[state->stage] :
        state->stage == FM_FINISHED ? 100 :
        state->stage == FM_LIVE_PACK ? 98 :
        state->stage == FM_LIVE_READ ? 96 :
        90 + 3 * state->base + (state->stage == FM_LIVE_QUERY ? 2 : 0);
    if (state->stage == FM_COLOR || state->stage == FM_LINE_SEARCH)
        progress += 23 * (state->iteration + FM_LUT_FIT_STEPS * (state->color.channels == 3)) /
                    (2 * FM_LUT_FIT_STEPS);
    if (progress > state->progress && progress < 100)
        state->progress = progress;
    return state->result;
}

unsigned FM_LutConvertModel_readOffset(const struct FM_LutConvertModel *state)
{
    return state->offset;
}

void FM_LutConvertModel_feed(struct FM_LutConvertModel *state, const char *data,
                             unsigned bytes, int eof)
{
    if (state->result != FM_LUT_CONVERT_READ)
        return;
    if (bytes > FM_LUT_MODEL_READ_BYTES || (!bytes && !eof) || (bytes && !data)) {
        state->result = FM_LUT_CONVERT_DATA;
        return;
    }
    state->input_bytes = data;
    state->offset += bytes;
    state->bytes = bytes;
    state->byte_at = 0;
    state->eof = eof;
    state->result = FM_LUT_CONVERT_WORK;
}

void FM_LutConvertModel_cancel(struct FM_LutConvertModel *state)
{
    if (state->result <= FM_LUT_CONVERT_READ)
        state->result = FM_LUT_CONVERT_CANCELLED;
}

unsigned FM_LutConvertModel_percent(const struct FM_LutConvertModel *state)
{
    return state->progress;
}

struct FM_LutConvertFiles FM_LutConvertModel_files(const struct FM_LutConvertModel *state, unsigned base)
{
    if (state->result != FM_LUT_CONVERT_DONE || base > 1)
        return (struct FM_LutConvertFiles){0};
    return state->outputs[base].files;
}
