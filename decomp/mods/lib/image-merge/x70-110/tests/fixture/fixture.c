#include "x70mod.h"
#include "x70_record_image_merge.h"

__attribute__((section(".text.x70mod_runtime")))
int nd_fixture_geometry(void *stage, const struct x70_image_plane planes[3], int copy)
{
    return x70_record_image_transfer(stage, &planes[0], &planes[1], &planes[2], copy);
}

__attribute__((section(".text.x70mod_runtime")))
int nd_fixture_blend(void *stage, const struct x70_image_plane planes[3], unsigned int weight_b)
{
    return x70_record_image_blend(stage, &planes[0], &planes[1], &planes[2], weight_b);
}

__attribute__((section(".text.x70mod_runtime")))
int nd_fixture_weighted(void *stage, const struct x70_image_plane planes[3],
    unsigned int weight_a, unsigned int weight_b, int copy)
{
    return x70_record_image_weighted_transfer(stage, &planes[0], &planes[1],
        &planes[2], weight_a, weight_b, copy);
}

__attribute__((section(".text.x70mod_runtime")))
int nd_fixture_plane(const struct record_image_description *record,
    struct x70_image_plane *plane)
{
    return x70_record_image_plane(record, plane);
}
