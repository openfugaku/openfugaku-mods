#include "image_registration.h"
#include "luma_internal.h"
#include <string.h>

#define MAX_LEVELS 5
#define MAX_SEARCH_SIDE 33
#define MAX_PATCH_SIDE 17

/* Caller-owned scratch, followed by the two packed lower-resolution pyramids.
 * A score surface avoids evaluating each competing peak a second time. */
struct match_workspace {
    double scores[MAX_SEARCH_SIDE * MAX_SEARCH_SIDE];
    uint8_t patch[MAX_PATCH_SIDE * MAX_PATCH_SIDE];
};
struct luma_level {
    const uint8_t *data;
    uint32_t width, height, stride;
};
enum patch_status {
    PATCH_OK, PATCH_TEXTURE, PATCH_CORRELATION, PATCH_AMBIGUOUS, PATCH_BOUNDARY
};

static uint32_t scratch_prefix(void)
{
    return (sizeof(struct match_workspace) + 7u) & ~7u;
}

int image_registration_match_requirements(uint32_t width, uint32_t height,
    const struct image_registration_match_options *options,
    uint32_t *scratch_bytes, uint32_t *match_count)
{
    uint32_t level, bytes = scratch_prefix(), margin, columns, rows;
    if (scratch_bytes) *scratch_bytes = 0;
    if (match_count) *match_count = 0;
    if (!options || !scratch_bytes || !match_count ||
        width < 2 || height < 2 || width > 16384 || height > 16384 ||
        options->levels < 1 || options->levels > MAX_LEVELS ||
        options->grid_columns < 2 || options->grid_columns > IMAGE_REGISTRATION_MAX_MATCHES ||
        options->grid_rows < 2 || options->grid_rows > IMAGE_REGISTRATION_MAX_MATCHES ||
        options->grid_columns * options->grid_rows > IMAGE_REGISTRATION_MAX_MATCHES ||
        options->patch_radius < 2 || options->patch_radius > 8 ||
        options->coarse_search_radius < 2 || options->coarse_search_radius > 16 ||
        options->refine_search_radius < 2 || options->refine_search_radius > 4 ||
        !options->min_variance || !options->min_correlation ||
        options->min_correlation > 65536 || !options->min_coarse_correlation ||
        options->min_coarse_correlation > 65536 || !options->peak_margin ||
        options->peak_margin > 65536 || !options->max_reverse_error)
        return IMAGE_REGISTRATION_INVALID_INPUT;

    /* Leave a complete search plus one neighbor for the subpixel peak fit.
     * Requiring distinct grid centers avoids counting repeated samples as
     * distributed support on very small planes. */
    margin = (options->patch_radius + options->coarse_search_radius + 1)
        << (options->levels - 1);
    columns = options->grid_columns;
    rows = options->grid_rows;
    if (width <= 2 * margin || height <= 2 * margin ||
        width - 2 * margin < columns || height - 2 * margin < rows)
        return IMAGE_REGISTRATION_INVALID_INPUT;
    *match_count = columns * rows;
    for (level = 1; level < options->levels; level++) {
        width /= 2;
        height /= 2;
        bytes += 2 * width * height;
    }
    *scratch_bytes = bytes;
    return IMAGE_REGISTRATION_OK;
}

static uint8_t *make_pyramid(const struct image_registration_luma *input,
    uint32_t count, uint8_t *storage, struct luma_level levels[MAX_LEVELS])
{
    uint32_t level, x, y;
    levels[0].data = input->data;
    levels[0].width = input->width;
    levels[0].height = input->height;
    levels[0].stride = input->stride;
    for (level = 1; level < count; level++) {
        const struct luma_level *previous = levels + level - 1;
        struct luma_level *current = levels + level;
        current->data = storage;
        current->width = previous->width / 2;
        current->height = previous->height / 2;
        current->stride = current->width;
        for (y = 0; y < current->height; y++) {
            const uint8_t *row = previous->data + 2 * y * previous->stride;
            for (x = 0; x < current->width; x++) {
                unsigned int total = row[2*x] + row[2*x+1]
                    + row[previous->stride+2*x] + row[previous->stride+2*x+1];
                storage[y * current->stride + x] = (uint8_t)((total + 2) / 4);
            }
        }
        storage += current->width * current->height;
    }
    return storage;
}

static int inside_patch(const struct luma_level *plane, int x, int y, int radius)
{
    return x >= radius && y >= radius && x + radius < (int)plane->width
        && y + radius < (int)plane->height;
}

static double reference_patch(const struct luma_level *plane, int x, int y,
    int radius, struct match_workspace *workspace, uint32_t *sum)
{
    int row, column;
    uint32_t squares = 0, index = 0;
    uint32_t count = (2 * radius + 1) * (2 * radius + 1);
    *sum = 0;
    for (row = -radius; row <= radius; row++) {
        const uint8_t *pixels = plane->data + (y + row) * plane->stride + x - radius;
        for (column = -radius; column <= radius; column++) {
            uint32_t value = *pixels++;
            workspace->patch[index++] = (uint8_t)value;
            *sum += value;
            squares += value * value;
        }
    }
    return (double)count * squares - (double)*sum * *sum;
}

/* Positive zero-mean normalized cross correlation, squared to avoid sqrt.
 * Pixel sums fit uint32_t even at the maximum 17x17 patch. Centered products
 * are evaluated in double, before multiplication could overflow uint32_t. */
static double correlation(const struct luma_level *plane, int x, int y, int radius,
    const struct match_workspace *workspace, uint32_t reference_sum,
    double reference_energy, double minimum_energy)
{
    int row, column;
    uint32_t sum = 0, squares = 0, cross = 0, index = 0;
    uint32_t count = (2 * radius + 1) * (2 * radius + 1);
    double energy, covariance, score;
    for (row = -radius; row <= radius; row++) {
        const uint8_t *pixels = plane->data + (y + row) * plane->stride + x - radius;
        for (column = -radius; column <= radius; column++) {
            uint32_t value = *pixels++;
            sum += value;
            squares += value * value;
            cross += value * workspace->patch[index++];
        }
    }
    energy = (double)count * squares - (double)sum * sum;
    covariance = (double)count * cross - (double)reference_sum * sum;
    if (energy < minimum_energy || covariance <= 0) return 0;
    score = covariance * covariance / (reference_energy * energy);
    return score > 1 ? 1 : score;
}

static double absolute(double value) { return value < 0 ? -value : value; }

static void refine_peak(const double *scores, int side, int x, int y,
    double *offset_x, double *offset_y)
{
    const double *peak = scores + y * side + x;
    double gx, gy, xx, yy, xy, determinant, dx, dy;
    *offset_x = *offset_y = 0;
    if (*peak >= 1. - 1.e-12) return;
    /* All nine samples must be actual, positively correlated candidates. */
    if (peak[-side-1] <= 0 || peak[-side] <= 0 || peak[-side+1] <= 0 ||
        peak[-1] <= 0 || peak[1] <= 0 || peak[side-1] <= 0 ||
        peak[side] <= 0 || peak[side+1] <= 0) return;
    gx = (peak[1] - peak[-1]) * .5;
    gy = (peak[side] - peak[-side]) * .5;
    xx = peak[1] + peak[-1] - 2 * *peak;
    yy = peak[side] + peak[-side] - 2 * *peak;
    xy = (peak[side+1] - peak[side-1] - peak[-side+1] + peak[-side-1]) * .25;
    determinant = xx * yy - xy * xy;
    if (xx >= 0 || yy >= 0 || determinant <= 1.e-12) return;
    dx = (xy * gy - yy * gx) / determinant;
    dy = (xy * gx - xx * gy) / determinant;
    if (absolute(dx) <= .75 && absolute(dy) <= .75) {
        *offset_x = dx;
        *offset_y = dy;
    }
}

static enum patch_status track(const struct luma_level *reference,
    const struct luma_level *frame, int x, int y,
    const struct image_registration_match_options *options,
    struct match_workspace *workspace, double *frame_x, double *frame_y,
    uint32_t *evaluations)
{
    int level, dx = 0, dy = 0;
    double subpixel_x = 0, subpixel_y = 0;
    uint32_t count = (2 * options->patch_radius + 1) * (2 * options->patch_radius + 1);
    double minimum_energy = options->min_variance / 65536. * count * count;
    for (level = (int)options->levels - 1; level >= 0; level--) {
        int rx = x >> level, ry = y >> level, sx, sy, best_x = 0, best_y = 0;
        int radius = level == (int)options->levels - 1
            ? options->coarse_search_radius : options->refine_search_radius;
        int side = 2 * radius + 1, patch_radius = options->patch_radius;
        uint32_t sum;
        double energy, best = -1, second = -1;
        if (!inside_patch(reference + level, rx, ry, patch_radius)) return PATCH_BOUNDARY;
        energy = reference_patch(reference + level, rx, ry, patch_radius, workspace, &sum);
        if (energy < minimum_energy) return PATCH_TEXTURE;
        if (level != (int)options->levels - 1) { dx *= 2; dy *= 2; }
        for (sy = -radius; sy <= radius; sy++) {
            for (sx = -radius; sx <= radius; sx++) {
                double score = -1;
                if (inside_patch(frame + level, rx + dx + sx, ry + dy + sy, patch_radius)) {
                    score = correlation(frame + level, rx + dx + sx, ry + dy + sy,
                        patch_radius, workspace, sum, energy, minimum_energy);
                    (*evaluations)++;
                }
                workspace->scores[(sy + radius) * side + sx + radius] = score;
                if (score > best) { best = score; best_x = sx; best_y = sy; }
            }
        }
        if (best < (level == 0 ? options->min_correlation
                              : options->min_coarse_correlation) / 65536.)
            return PATCH_CORRELATION;
        /* A competing peak must be outside the best peak's 3x3 neighborhood. */
        for (sy = -radius; sy <= radius; sy++) for (sx = -radius; sx <= radius; sx++) {
            double score = workspace->scores[(sy + radius) * side + sx + radius];
            if ((sx < best_x - 1 || sx > best_x + 1 || sy < best_y - 1 || sy > best_y + 1)
                && score > second) second = score;
        }
        if (second >= 0 && best - second < options->peak_margin / 65536.)
            return PATCH_AMBIGUOUS;
        if (best_x == -radius || best_x == radius || best_y == -radius || best_y == radius)
            return PATCH_BOUNDARY;
        if (level == 0) refine_peak(workspace->scores, side, best_x + radius,
            best_y + radius, &subpixel_x, &subpixel_y);
        dx += best_x;
        dy += best_y;
    }
    *frame_x = x + dx + subpixel_x;
    *frame_y = y + dy + subpixel_y;
    return PATCH_OK;
}

static int match_failure(struct image_registration_match_result *result, int status)
{
    result->status = status;
    return status;
}

int image_registration_match_images(const struct image_registration_luma *reference,
    const struct image_registration_luma *frame,
    const struct image_registration_match_options *options,
    void *scratch, uint32_t scratch_bytes,
    struct image_registration_match *matches, uint32_t match_capacity,
    struct image_registration_match_result *result)
{
    struct luma_level reference_levels[MAX_LEVELS], frame_levels[MAX_LEVELS];
    struct match_workspace *workspace = scratch;
    uint8_t *storage;
    uint32_t required, candidates, margin, row, column, index = 0;
    if (!result) return IMAGE_REGISTRATION_INVALID_INPUT;
    memset(result, 0, sizeof(*result));
    if (!image_registration_luma_valid(reference) || !image_registration_luma_valid(frame) ||
        reference->width != frame->width || reference->height != frame->height ||
        !matches || !scratch || ((uintptr_t)scratch & 7u) ||
        image_registration_match_requirements(reference->width, reference->height,
            options, &required, &candidates) != IMAGE_REGISTRATION_OK)
        return match_failure(result, IMAGE_REGISTRATION_INVALID_INPUT);
    if (scratch_bytes < required || match_capacity < candidates)
        return match_failure(result, IMAGE_REGISTRATION_INSUFFICIENT_STORAGE);

    storage = (uint8_t *)scratch + scratch_prefix();
    storage = make_pyramid(reference, options->levels, storage, reference_levels);
    make_pyramid(frame, options->levels, storage, frame_levels);
    memset(matches, 0, candidates * sizeof(*matches));
    result->candidates = candidates;
    margin = (options->patch_radius + options->coarse_search_radius + 1)
        << (options->levels - 1);
    for (row = 0; row < options->grid_rows; row++) {
        for (column = 0; column < options->grid_columns; column++, index++) {
            struct image_registration_match *match = matches + index;
            int x = margin + column * (reference->width - 1 - 2 * margin) / (options->grid_columns - 1);
            int y = margin + row * (reference->height - 1 - 2 * margin) / (options->grid_rows - 1);
            int reverse_x, reverse_y;
            double fx, fy, back_x, back_y, closure_x, closure_y, limit;
            enum patch_status status;
            match->reference_x = x * 65536;
            match->reference_y = y * 65536;
            status = track(reference_levels, frame_levels, x, y, options,
                workspace, &fx, &fy, &result->evaluations);
            if (status != PATCH_OK) {
                if (status == PATCH_TEXTURE) result->rejected_texture++;
                else if (status == PATCH_CORRELATION) result->rejected_correlation++;
                else if (status == PATCH_AMBIGUOUS) result->rejected_ambiguous++;
                else result->rejected_boundary++;
                continue;
            }
            reverse_x = (int)(fx + .5);
            reverse_y = (int)(fy + .5);
            status = track(frame_levels, reference_levels, reverse_x, reverse_y,
                options, workspace, &back_x, &back_y, &result->evaluations);
            closure_x = status == PATCH_OK ? fx - x + back_x - reverse_x : 0;
            closure_y = status == PATCH_OK ? fy - y + back_y - reverse_y : 0;
            limit = options->max_reverse_error / 65536.;
            if (status != PATCH_OK || closure_x * closure_x + closure_y * closure_y > limit * limit) {
                result->rejected_reverse++;
                continue;
            }
            match->frame_x = (int32_t)(fx * 65536. + .5);
            match->frame_y = (int32_t)(fy * 65536. + .5);
            match->flags = IMAGE_REGISTRATION_MATCH_VALID;
            result->matched++;
        }
    }
    return IMAGE_REGISTRATION_OK;
}
