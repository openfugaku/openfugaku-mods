#include "image_registration.h"
#include "luma_internal.h"
#include <string.h>

static struct image_registration_luma raster_view(const struct image_registration_raster *raster)
{
    struct image_registration_luma view;
    view.data = raster->data;
    view.bytes = raster->bytes;
    view.width = raster->width;
    view.height = raster->height;
    view.stride = raster->stride;
    return view;
}

static uint32_t extent(const struct image_registration_luma *plane)
{
    /* Call only after the public byte-extent check. */
    return (plane->height - 1) * plane->stride + plane->width;
}

static int overlap(const struct image_registration_luma *a,
    const struct image_registration_luma *b)
{
    uintptr_t start_a = (uintptr_t)a->data, start_b = (uintptr_t)b->data;
    uint32_t size_a = extent(a), size_b = extent(b);
    if (start_a > UINTPTR_MAX - size_a || start_b > UINTPTR_MAX - size_b) return 1;
    return start_a < start_b + size_b && start_b < start_a + size_a;
}

static int warp_failure(struct image_registration_warp_result *result, int status)
{
    result->status = status;
    return status;
}

int image_registration_warp_luma(const struct image_registration_luma *source,
    const struct image_registration_luma *source_validity,
    const struct image_registration_transform *registration,
    const struct image_registration_raster *destination,
    const struct image_registration_raster *validity,
    struct image_registration_warp_result *result)
{
    struct image_registration_luma output_view, validity_view;
    const int32_t *matrix;
    uint32_t x, y;
    int64_t determinant;
    if (!result) return IMAGE_REGISTRATION_INVALID_INPUT;
    memset(result, 0, sizeof(*result));
    if (!image_registration_luma_valid(source) || !destination || !validity || !registration)
        return warp_failure(result, IMAGE_REGISTRATION_INVALID_INPUT);
    output_view = raster_view(destination);
    validity_view = raster_view(validity);
    if (!image_registration_luma_valid(&output_view) || !image_registration_luma_valid(&validity_view) ||
        destination->width != validity->width || destination->height != validity->height ||
        (source_validity && (!image_registration_luma_valid(source_validity) ||
            source_validity->width != source->width || source_validity->height != source->height)) ||
        overlap(&output_view, &validity_view) || overlap(&output_view, source) ||
        overlap(&validity_view, source) || (source_validity &&
            (overlap(&output_view, source_validity) || overlap(&validity_view, source_validity))))
        return warp_failure(result, IMAGE_REGISTRATION_INVALID_INPUT);
    matrix = registration->matrix;
    determinant = (int64_t)matrix[0] * matrix[3] - (int64_t)matrix[1] * matrix[2];
    if (registration->status != IMAGE_REGISTRATION_OK || determinant <= 0)
        return warp_failure(result, IMAGE_REGISTRATION_UNSAFE_TRANSFORM);

    for (y = 0; y < destination->height; y++) {
        uint8_t *output = destination->data + y * destination->stride;
        uint8_t *mask = validity->data + y * validity->stride;
        int64_t position_x = (int64_t)matrix[1] * y + matrix[4];
        int64_t position_y = (int64_t)matrix[3] * y + matrix[5];
        for (x = 0; x < destination->width; x++, position_x += matrix[0], position_y += matrix[2]) {
            uint32_t ix, iy, nx, ny, fx, fy, top, bottom;
            const uint8_t *row_a, *row_b;
            output[x] = mask[x] = 0;
            if (position_x < 0 || position_y < 0 ||
                position_x > (int64_t)(source->width - 1) * 65536 ||
                position_y > (int64_t)(source->height - 1) * 65536) {
                result->invalid_pixels++;
                continue;
            }
            ix = (uint32_t)(position_x >> 16);
            iy = (uint32_t)(position_y >> 16);
            fx = (uint32_t)position_x & 65535;
            fy = (uint32_t)position_y & 65535;
            nx = fx ? ix + 1 : ix;
            ny = fy ? iy + 1 : iy;
            if (source_validity) {
                row_a = source_validity->data + iy * source_validity->stride;
                row_b = source_validity->data + ny * source_validity->stride;
                if (!row_a[ix] || !row_a[nx] || !row_b[ix] || !row_b[nx]) {
                    result->invalid_pixels++;
                    continue;
                }
            }
            row_a = source->data + iy * source->stride;
            row_b = source->data + ny * source->stride;
            top = row_a[ix] * (65536 - fx) + row_a[nx] * fx;
            bottom = row_b[ix] * (65536 - fx) + row_b[nx] * fx;
            output[x] = (uint8_t)(((uint64_t)top * (65536 - fy) + (uint64_t)bottom * fy
                + ((uint64_t)1 << 31)) >> 32);
            mask[x] = 1;
            result->valid_pixels++;
        }
    }
    return IMAGE_REGISTRATION_OK;
}

uint32_t image_registration_crop_scratch_bytes(uint32_t width)
{
    return width >= 2 && width <= 16384 ? 2 * width * sizeof(uint32_t) : 0;
}

int image_registration_valid_crop(const struct image_registration_luma *validity,
    void *scratch, uint32_t scratch_bytes, struct image_registration_rect *rectangle)
{
    uint32_t *heights = scratch, *stack;
    uint32_t x, y, required, best_area = 0;
    if (!rectangle) return IMAGE_REGISTRATION_INVALID_INPUT;
    memset(rectangle, 0, sizeof(*rectangle));
    if (!image_registration_luma_valid(validity) || !scratch || ((uintptr_t)scratch & 7u))
        return IMAGE_REGISTRATION_INVALID_INPUT;
    required = image_registration_crop_scratch_bytes(validity->width);
    if (scratch_bytes < required) return IMAGE_REGISTRATION_INSUFFICIENT_STORAGE;
    memset(heights, 0, validity->width * sizeof(*heights));
    stack = heights + validity->width;
    for (y = 0; y < validity->height; y++) {
        const uint8_t *pixels = validity->data + y * validity->stride;
        uint32_t depth = 0;
        for (x = 0; x < validity->width; x++) heights[x] = pixels[x] ? heights[x] + 1 : 0;
        /* Monotonic histogram stack: each column enters/leaves at most once
         * per row. The sentinel column drains the stack without an extra slot. */
        for (x = 0; x <= validity->width; x++) {
            uint32_t height = x < validity->width ? heights[x] : 0;
            while (depth && heights[stack[depth - 1]] > height) {
                uint32_t candidate_height = heights[stack[--depth]];
                uint32_t left = depth ? stack[depth - 1] + 1 : 0;
                uint32_t area = candidate_height * (x - left);
                if (area > best_area) {
                    best_area = area;
                    rectangle->x = left;
                    rectangle->y = y + 1 - candidate_height;
                    rectangle->width = x - left;
                    rectangle->height = candidate_height;
                }
            }
            if (x < validity->width) stack[depth++] = x;
        }
    }
    return IMAGE_REGISTRATION_OK;
}
