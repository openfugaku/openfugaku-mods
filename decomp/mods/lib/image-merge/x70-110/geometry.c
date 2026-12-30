#include "x70_record_image_merge.h"

/* Validated ABI of the stock rec_process_stage_68 mode-7 request. The
 * coefficients pointer is at +0xc; its native constructor supplies four
 * values. The fifth operand pointer is present even for a two-input job. */
struct image_merge_command {
    unsigned int operation, source, unused;
    const unsigned int *coefficients;
    unsigned int reserved[3];
};
extern int record_current_process_geometry(struct stage_state *,
    const struct image_merge_command *, const struct record_image_description *const *,
    unsigned int, struct record_image_description *);

/* X70 EXR II has 512 MiB DRAM and bit30 selects its uncached CPU alias.
 * Image-resource allocations start above the lower 32 MiB. Canonicalize here,
 * outside the camera-independent carry tree, before any overlap comparison. */
static int bus_plane(const struct x70_image_plane *plane)
{
    return x70_image_plane_valid(plane) && plane->address >= 0x02000000u &&
        plane->address < 0x20000000u && plane->capacity <= 0x20000000u - plane->address &&
        !(plane->address & 31) && !(plane->pitch & 1) && !(plane->row_bytes & 1) &&
        /* Bound this adapter to X70 still-image dimensions (4896x3264),
         * including padded strides; it is not a general geometry frontend. */
        plane->row_bytes <= 9792 && plane->rows <= 3264 && plane->pitch <= 0xfffe &&
        plane->capacity <= 0x7fffffffu && plane->format == 0;
}

int x70_record_image_plane(const struct record_image_description *record,
    struct x70_image_plane *plane)
{
    struct x70_image_plane value;
    if (!record || !plane || record->height <= 0 || record->value_8 <= 0 ||
        record->address >= 0x60000000u) return X70_IMAGE_MERGE_INVALID;
    value.address = record->address & 0x3fffffffu;
    value.capacity = (unsigned int)record->value_8;
    value.pitch = record->stride;
    value.row_bytes = record->width;
    value.rows = (unsigned int)record->height;
    value.format = (unsigned int)record->mode;
    if (!bus_plane(&value)) return X70_IMAGE_MERGE_INVALID;
    *plane = value;
    return X70_IMAGE_MERGE_OK;
}

static struct record_image_description description(const struct x70_image_plane *plane)
{
    struct record_image_description record;
    record.mode = (int)plane->format;
    record.address = plane->address | 0x40000000u;
    record.value_8 = (int)plane->capacity;
    record.stride = plane->pitch;
    record.width = plane->row_bytes;
    record.height = (int)plane->rows;
    record.flags = 0; /* Geometry consumes address/stride/width/height only. */
    return record;
}

int x70_record_image_blend(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int weight_b)
{
    struct record_image_description first, second, destination;
    const struct record_image_description *operands[5];
    unsigned int coefficients[4];
    struct image_merge_command command;
    if (!stage || weight_b > 256 || !bus_plane(a) || !bus_plane(b) || !bus_plane(output) ||
        !x70_image_planes_match(a, b) || !x70_image_planes_match(a, output))
        return X70_IMAGE_MERGE_INVALID;
    if (x70_image_planes_overlap(a, output) || x70_image_planes_overlap(b, output))
        return X70_IMAGE_MERGE_OVERLAP;
    first = description(a); second = description(b); destination = description(output);
    operands[0] = &first; operands[1] = &second;
    operands[2] = operands[3] = operands[4] = 0;
    coefficients[0] = 256 - weight_b;
    coefficients[1] = weight_b;
    coefficients[2] = coefficients[3] = 0;
    command.operation = 7; command.source = command.unused = 0;
    command.coefficients = coefficients;
    command.reserved[0] = command.reserved[1] = command.reserved[2] = 0;
    return record_current_process_geometry(stage, &command, operands, 2, &destination) == 1 ?
        X70_IMAGE_MERGE_OK : X70_IMAGE_MERGE_IO;
}

int x70_record_image_transfer(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output, int copy)
{
    if (copy != 0 && copy != 1) return X70_IMAGE_MERGE_INVALID;
    return x70_record_image_blend(stage, a, b, output, copy ? 0 : 128);
}

int x70_record_image_weighted_transfer(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int weight_a, unsigned int weight_b, int copy)
{
    if (weight_a > 256 || weight_b > 256 || weight_a + weight_b != 256 ||
        (copy != 0 && copy != 1) || (copy && weight_b))
        return X70_IMAGE_MERGE_INVALID;
    return x70_record_image_blend(stage, a, b, output, weight_b);
}
