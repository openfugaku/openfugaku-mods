#include "fm_still_align.h"

#define Q16(value) ((uint32_t)((value) * 65536.0 + 0.5))
enum { REDUCTION = FM_STILL_ALIGN_REDUCTION, COLUMNS = 16, ROWS = 10, SLOTS = COLUMNS * ROWS };

/* Mean of the four brightness values in the two middle rows of four. */
void FM_StillAlign_luma(const struct FM_StillPicture *picture, uint8_t *luma,
                        unsigned int first, unsigned int rows)
{
    unsigned int width = picture->width / REDUCTION, x, y;
    for (y = first; y < first + rows; ++y) {
        const uint8_t *a = picture->data + (y * REDUCTION + 1) * picture->stride;
        const uint8_t *b = a + picture->stride;
        uint8_t *out = luma + y * width;
        for (x = 0; x < width; ++x, a += 2 * REDUCTION, b += 2 * REDUCTION)
            out[x] = (uint8_t)((a[0] + a[1] + a[4] + a[5] + b[0] + b[1] + b[4] + b[5] + 4) >> 3);
    }
}

static int64_t magnitude(int64_t value) { return value < 0 ? -value : value; }

/* The fitted image's matrix in full-size pixels: a reduced pixel's centre lies
 * at 4 x + 1.5. */
static void enlarge(const int32_t in[6], int32_t out[6])
{
    const int64_t half = REDUCTION - 1;     /* twice the centre */
    int i;
    for (i = 0; i < 4; ++i) out[i] = in[i];
    out[4] = (int32_t)((int64_t)in[4] * REDUCTION + (half * (65536 - in[0] - in[1])) / 2);
    out[5] = (int32_t)((int64_t)in[5] * REDUCTION + (half * (65536 - in[2] - in[3])) / 2);
}

static unsigned int corner_displacement(const int32_t m[6], unsigned int width, unsigned int height)
{
    int64_t worst = 0, dx, dy;
    int i;
    for (i = 0; i < 4; ++i) {
        int64_t x = i & 1 ? width - 1 : 0, y = i & 2 ? height - 1 : 0;
        dx = magnitude(m[0] * x + m[1] * y + m[4] - x * 65536);
        dy = magnitude(m[2] * x + m[3] * y + m[5] - y * 65536);
        if (dx > worst) worst = dx;
        if (dy > worst) worst = dy;
    }
    return worst > 0x7fffffff ? 0x7fffffff : (unsigned int)worst;
}

/* A repeating pattern has no patch that matches in one place only, and a fit can
 * lack support for other reasons. A picture that never moved still shows it:
 * it differs from the reference clearly less than one step to any side would,
 * or hardly at all. */
static int in_place(const uint8_t *a, const uint8_t *b, uint32_t width, uint32_t height)
{
    const int step[5] = {0, 1, -1, (int)width, -(int)width};
    uint32_t x, y, n = 0, sum[5] = {0, 0, 0, 0, 0};
    int i, offset = 0;
    for (y = 1; y < height - 1; y += 3)
        for (x = 1; x < width - 1; x += 3, ++n) offset += b[y * width + x] - a[y * width + x];
    offset /= (int)n;
    for (y = 1; y < height - 1; y += 3)
        for (x = 1; x < width - 1; x += 3)
            for (i = 0; i < 5; ++i) {
                int d = b[y * width + x] - a[(int)(y * width + x) + step[i]] - offset;
                sum[i] += (uint32_t)(d < 0 ? -d : d);
            }
    if (sum[0] <= n) return 1;
    for (i = 1; i < 5; ++i)
        if (sum[i] < sum[0] + sum[0] / 8) return 0;
    return 1;
}

enum FM_StillAlignment FM_StillAlign_fit(const uint8_t *reference, const uint8_t *picture,
    unsigned int width, unsigned int height, void *scratch, struct FM_StillFit *fit)
{
    static const struct image_registration_match_options matching = {
        .levels = 4, .grid_columns = COLUMNS, .grid_rows = ROWS, .patch_radius = 5,
        .coarse_search_radius = 4, .refine_search_radius = 2, .min_variance = Q16(4),
        .min_correlation = Q16(.6), .min_coarse_correlation = Q16(.25),
        .peak_margin = Q16(.025), .max_reverse_error = Q16(.5),
    };
    static const struct image_registration_options fitting = {
        .model = IMAGE_REGISTRATION_SIMILARITY, .hypotheses = 256, .seed = 1,
        .min_inliers = 10, .min_inlier_fraction = Q16(.35), .inlier_error = Q16(.6),
        .max_mean_squared_error = Q16(.15), .min_occupied_cells = 5,
        .min_span_x = Q16(.4), .min_span_y = Q16(.4),
        .min_determinant = Q16(.97), .max_determinant = Q16(1.03),
        .max_corner_displacement = Q16(16),
    };
    struct image_registration_luma a, b;
    struct image_registration_match_result matched;
    struct image_registration_result result;
    struct work { struct image_registration_match matches[SLOTS]; union image_registration_workspace fit; } *work = scratch;
    const unsigned int own = (sizeof *work + 7) & ~7u;
    uint32_t bytes, count;
    int i;
    width /= REDUCTION;
    height /= REDUCTION;
    for (i = 0; i < 6; ++i) fit->matrix[i] = i == 0 || i == 3 ? 65536 : 0;
    fit->matches = fit->inliers = fit->textured = fit->displacement = 0;
    a = (struct image_registration_luma){reference, width * height, width, height, width};
    b = (struct image_registration_luma){picture, width * height, width, height, width};
    if (image_registration_match_requirements(width, height, &matching, &bytes, &count) ||
        bytes > FM_STILL_ALIGN_SCRATCH_BYTES - own || count > SLOTS ||
        image_registration_match_images(&a, &b, &matching, (uint8_t *)scratch + own, bytes, work->matches, count, &matched))
        return FM_STILL_UNRELATED;
    fit->matches = matched.matched;
    fit->textured = matched.candidates - matched.rejected_texture;
    if (fit->textured < fitting.min_inliers) return FM_STILL_ALIGNED;
    if (image_registration_fit(work->matches, count, width, height, &fitting, &work->fit, &result))
        return in_place(reference, picture, width, height) ? FM_STILL_ALIGNED : FM_STILL_UNRELATED;
    fit->inliers = result.inliers;
    enlarge(result.matrix, fit->matrix);
    fit->displacement = corner_displacement(fit->matrix, width * REDUCTION, height * REDUCTION);
    if (fit->displacement > (FM_STILL_ALIGN_BORDER - 2) * 65536u) return FM_STILL_UNRELATED;
    return fit->displacement < Q16(.3) ? FM_STILL_ALIGNED : FM_STILL_MOVED;
}
