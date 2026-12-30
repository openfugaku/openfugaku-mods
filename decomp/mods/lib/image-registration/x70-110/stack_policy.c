#include "x70_registration_stack.h"

static unsigned int population(unsigned int bits)
{
    unsigned int count = 0;
    while (bits) { count += bits & 1; bits >>= 1; }
    return count;
}

int x70_registration_stack_validate(const unsigned int *reference,
    const unsigned int *frame, unsigned int count, unsigned int width, unsigned int height,
    const struct x70_registration_affine_result *fit,
    const struct x70_registration_stack_policy *p, struct x70_registration_stack_quality *out)
{
    struct x70_registration_stack_quality q = {0};
    unsigned int i, cells = 0, min_x = width, min_y = height, max_x = 0, max_y = 0;
    long long determinant;
    if (!reference || !frame || !fit || !p || !out || count < 3 || count > 512 ||
        width < 16 || width > 8191 || height < 16 || height > 8191 ||
        p->minimum_pairs < 3 || p->minimum_pairs > count || !p->residual_q3 || p->residual_q3 > 128 ||
        p->minimum_inlier_percent > 100 || p->minimum_cells < 4 || p->minimum_cells > 9 ||
        p->minimum_span_percent > 100 || p->border < 8 ||
        p->border >= width / 2 || p->border >= height / 2)
        return X70_REGISTRATION_INVALID;
    *out = q;
    if (fit->status || fit->stock_status != 1) return X70_REGISTRATION_REJECTED;
    /* Limit scale/shear before projecting coordinates. This also bounds every
     * product/square below signed-64 overflow for malformed matrices. */
    if (fit->matrix[0] < 32768 || fit->matrix[0] > 98304 ||
        fit->matrix[3] < 32768 || fit->matrix[3] > 98304 ||
        fit->matrix[1] < -32768 || fit->matrix[1] > 32768 ||
        fit->matrix[2] < -32768 || fit->matrix[2] > 32768)
        return X70_REGISTRATION_REJECTED;
    determinant = (long long)fit->matrix[0] * fit->matrix[3] - (long long)fit->matrix[1] * fit->matrix[2];
    if (determinant <= 0) return X70_REGISTRATION_REJECTED;
    for (i = 0; i < count; ++i) {
        unsigned int x = reference[i] >> 16, y = reference[i] & 0xffff;
        unsigned int tx = frame[i] >> 16, ty = frame[i] & 0xffff;
        long long dx, dy;
        if (x == 0xffff || tx == 0xffff) continue;
        if (y == 0xffff || ty == 0xffff || x >= width * 8 || tx >= width * 8 ||
            y >= height * 8 || ty >= height * 8) return X70_REGISTRATION_INVALID;
        ++q.pairs;
        dx = (long long)fit->matrix[0] * x + (long long)fit->matrix[1] * y +
            (long long)fit->matrix[4] * 8 - (long long)tx * 65536;
        dy = (long long)fit->matrix[2] * x + (long long)fit->matrix[3] * y +
            (long long)fit->matrix[5] * 8 - (long long)ty * 65536;
        /* Check bounds before squaring so arbitrary translation words cannot
         * overflow. Compare radial residuals at the recorded Q3 precision. */
        if (dx < -(long long)p->residual_q3 * 65536 || dx > (long long)p->residual_q3 * 65536 ||
            dy < -(long long)p->residual_q3 * 65536 || dy > (long long)p->residual_q3 * 65536 ||
            dx * dx + dy * dy > (long long)p->residual_q3 * p->residual_q3 * 65536 * 65536) continue;
        ++q.inliers;
        x /= 8; y /= 8;
        cells |= 1u << ((y * 3 / height) * 3 + x * 3 / width);
        q.quadrants |= 1u << ((y >= height / 2) * 2 + (x >= width / 2));
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
    }
    q.cells = population(cells);
    if (q.inliers) { q.span_x = max_x - min_x; q.span_y = max_y - min_y; }
    *out = q;
    if (q.inliers < p->minimum_pairs || q.inliers * 100 < q.pairs * p->minimum_inlier_percent ||
        q.cells < p->minimum_cells || q.quadrants != 15 ||
        q.span_x * 100 < width * p->minimum_span_percent ||
        q.span_y * 100 < height * p->minimum_span_percent) return X70_REGISTRATION_REJECTED;
    /* An affine image of a rectangle is convex: all four corners inside the
     * source certify the whole interior, including bilinear support. */
    for (i = 0; i < 4; ++i) {
        unsigned int x = i & 1 ? width - p->border - 1 : p->border;
        unsigned int y = i & 2 ? height - p->border - 1 : p->border;
        long long sx = (long long)fit->matrix[0] * x + (long long)fit->matrix[1] * y + fit->matrix[4];
        long long sy = (long long)fit->matrix[2] * x + (long long)fit->matrix[3] * y + fit->matrix[5];
        if (sx < 65536 || sy < 65536 || sx > (long long)(width - 2) * 65536 ||
            sy > (long long)(height - 2) * 65536) return X70_REGISTRATION_REJECTED;
    }
    return X70_REGISTRATION_OK;
}
