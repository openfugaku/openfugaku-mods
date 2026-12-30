#include "image_registration.h"
#include <string.h>

static int failure(struct image_registration_transform *output, int status)
{
    if (output) {
        memset(output, 0, sizeof(*output));
        output->status = status;
    }
    return status;
}

static int positive(const int32_t matrix[6])
{
    /* The difference of these signed 32-bit products fits int64_t. */
    return (int64_t)matrix[0] * matrix[3] > (int64_t)matrix[1] * matrix[2];
}

static int valid_transform(const struct image_registration_transform *transform)
{
    return transform && transform->status == IMAGE_REGISTRATION_OK && positive(transform->matrix);
}

static int valid_limits(const struct image_registration_transform_limits *limits)
{
    return limits && limits->width >= 2 && limits->width <= 16384 &&
        limits->height >= 2 && limits->height <= 16384 && limits->min_determinant &&
        limits->max_determinant >= limits->min_determinant;
}

/* Keep all arithmetic in double until one publication. Bounds and rounding loss
 * are checked on the matrix the renderer will actually consume. The affine
 * error/displacement norms attain their maxima over a rectangle at corners. */
static int publish(const double raw[6], const struct image_registration_transform_limits *limits,
    struct image_registration_transform *output)
{
    struct image_registration_transform candidate;
    double quantized[6], determinant;
    double motion_limit = limits->max_corner_displacement / 65536.;
    double error_limit = limits->max_quantization_error / 65536.;
    unsigned int i;
    memset(&candidate, 0, sizeof(candidate));
    for (i = 0; i < 6; i++) {
        double scaled;
        if (!(raw[i] >= INT32_MIN / 65536. && raw[i] <= INT32_MAX / 65536.))
            return failure(output, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
        scaled = raw[i] * 65536.;
        candidate.matrix[i] = (int32_t)(scaled >= 0 ? scaled + .5 : scaled - .5);
        quantized[i] = candidate.matrix[i] / 65536.;
    }
    determinant = quantized[0] * quantized[3] - quantized[1] * quantized[2];
    if (!(determinant >= limits->min_determinant / 65536. &&
          determinant <= limits->max_determinant / 65536.))
        return failure(output, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    for (i = 0; i < 4; i++) {
        double x = (i & 1) ? limits->width - 1. : 0;
        double y = (i & 2) ? limits->height - 1. : 0;
        double dx = (quantized[0] - 1)*x + quantized[1]*y + quantized[4];
        double dy = quantized[2]*x + (quantized[3] - 1)*y + quantized[5];
        double ex = (quantized[0]-raw[0])*x + (quantized[1]-raw[1])*y + quantized[4]-raw[4];
        double ey = (quantized[2]-raw[2])*x + (quantized[3]-raw[3])*y + quantized[5]-raw[5];
        if (!(dx*dx + dy*dy <= motion_limit*motion_limit &&
              ex*ex + ey*ey <= error_limit*error_limit))
            return failure(output, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    }
    *output = candidate;
    return IMAGE_REGISTRATION_OK;
}

int image_registration_transform_from_fit(const struct image_registration_result *fit,
    struct image_registration_transform *output)
{
    if (!output || !fit) return failure(output, IMAGE_REGISTRATION_INVALID_INPUT);
    if (fit->status != IMAGE_REGISTRATION_OK || !positive(fit->matrix))
        return failure(output, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    output->status = IMAGE_REGISTRATION_OK;
    memcpy(output->matrix, fit->matrix, sizeof(output->matrix));
    return IMAGE_REGISTRATION_OK;
}

int image_registration_transform_compose(const struct image_registration_transform *first,
    const struct image_registration_transform *second,
    const struct image_registration_transform_limits *limits,
    struct image_registration_transform *output)
{
    double a[6], b[6], combined[6];
    unsigned int i;
    if (!output || !first || !second || !valid_limits(limits))
        return failure(output, IMAGE_REGISTRATION_INVALID_INPUT);
    if (!valid_transform(first) || !valid_transform(second))
        return failure(output, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    for (i = 0; i < 6; i++) { a[i] = first->matrix[i]/65536.; b[i] = second->matrix[i]/65536.; }
    combined[0] = b[0]*a[0] + b[1]*a[2];
    combined[1] = b[0]*a[1] + b[1]*a[3];
    combined[2] = b[2]*a[0] + b[3]*a[2];
    combined[3] = b[2]*a[1] + b[3]*a[3];
    combined[4] = b[0]*a[4] + b[1]*a[5] + b[4];
    combined[5] = b[2]*a[4] + b[3]*a[5] + b[5];
    return publish(combined, limits, output);
}

int image_registration_transform_rebase(const struct image_registration_transform *input,
    const struct image_registration_plane_map *reference_map,
    const struct image_registration_plane_map *frame_map,
    const struct image_registration_transform_limits *limits,
    struct image_registration_transform *output)
{
    double matrix[6], rebased[6], rx, ry, fx, fy, ox, oy;
    unsigned int i;
    if (!output || !input || !reference_map || !frame_map || !valid_limits(limits) ||
        reference_map->scale_x <= 0 || reference_map->scale_y <= 0 ||
        frame_map->scale_x <= 0 || frame_map->scale_y <= 0)
        return failure(output, IMAGE_REGISTRATION_INVALID_INPUT);
    if (!valid_transform(input)) return failure(output, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    for (i = 0; i < 6; i++) matrix[i] = input->matrix[i]/65536.;
    rx = reference_map->scale_x/65536.; ry = reference_map->scale_y/65536.;
    fx = frame_map->scale_x/65536.; fy = frame_map->scale_y/65536.;
    ox = reference_map->origin_x/65536.; oy = reference_map->origin_y/65536.;
    rebased[0] = fx*matrix[0]/rx;
    rebased[1] = fx*matrix[1]/ry;
    rebased[2] = fy*matrix[2]/rx;
    rebased[3] = fy*matrix[3]/ry;
    rebased[4] = frame_map->origin_x/65536. + fx*matrix[4] - rebased[0]*ox - rebased[1]*oy;
    rebased[5] = frame_map->origin_y/65536. + fy*matrix[5] - rebased[2]*ox - rebased[3]*oy;
    return publish(rebased, limits, output);
}
