#include "api.h"
#include "x70mod.h"
#include "fm_raf_metadata.h"
#include "raf_count.h"

#define RAF_DATA_TAG 0xc000
#define MEASURE_BYTES 1024
#define RAF_METADATA_MAX_ADDED 32 /* all registered transforms together */

extern const unsigned short metadata_raf_tags[];
static struct FM_RafTransform *transforms;

void FM_PictureMetadata_registerRaf(struct FM_RafTransform *transform)
{
    transform->next = transforms;
    transforms = transform;
}

static int serialize(void *destination, const void *source, const unsigned short *tags,
                     unsigned int count)
{
    struct FM_RafTransform *transform;
    int size = raf_write_tag_records(source, destination, tags, count);
    for (transform = transforms; transform; transform = transform->next)
        size = transform->apply(destination, size);
    return size;
}
/* XP5 packers measure with a null destination and pad from the result, so the
 * size must include what the transforms add. They never resize RAFData, by far
 * the largest record, so measure every other tag in a scratch directory and
 * add its growth to the stock size. */
static int measure(const void *source)
{
    unsigned char scratch[MEASURE_BYTES];
    unsigned short tags[FM_RAF_TAG_COUNT];
    unsigned int index, count = 0;
    int stock = raf_write_tag_records(source, 0, metadata_raf_tags, FM_RAF_TAG_COUNT);
    int small;
    for (index = 0; index < FM_RAF_TAG_COUNT; ++index)
        if (metadata_raf_tags[index] != RAF_DATA_TAG)
            tags[count++] = metadata_raf_tags[index];
    small = raf_write_tag_records(source, 0, tags, count);
    if (small > MEASURE_BYTES - RAF_METADATA_MAX_ADDED) return stock;
    return stock + serialize(scratch, source, tags, count) - small;
}
int metadata_write_raf_tags(void *destination, const void *source)
{
    if (!destination && transforms) return measure(source);
    return serialize(destination, source, metadata_raf_tags, FM_RAF_TAG_COUNT);
}
FM_OVERRIDE(metadata_write_raf_tags);
