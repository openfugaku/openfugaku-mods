/* The X70's RAF crop for wide ratios on the X100F 2.12 (../../exr2/raf-crop/raf_crop.c aspect_rafdata).
 *
 * The X100F's RAF metadata serializer is metadata_write_raf_tags 0x28b59e4 (unit 7): it calls the record writer
 * 0xc27e14(source, destination, tags 0x28b748c, 11) for the tags 0x100, 0x110, 0x111, 0x112, 0x113, 0x115, 0x130,
 * 0x131, 0x141, 0x9650 and 0xc000, laid out by the rule table 0xea5684 (12 bytes a tag: id, length, unit, endian,
 * source offset). RAFData 0xc000 is 21,984 bytes copied raw from the record context, the X70's length; the 0x115
 * RawImageAspectRatio hint is already in the list (still-crop sets it to the selected ratio). The serialized buffer is
 * a big-endian record count, then per record a big-endian tag and length and the data, as on the X70.
 *
 * As the X70: for a ratio wider than the 3:2 frame, the serialized RAFData copy takes the crop the way stock writes
 * 16:9 (pairs 1/4 height only, 2/5/6 width x height, aspect code 2 at +0xd4, the JPEG height and width at +0x16f8 /
 * +0x16fc), so Lightroom crops the RAW; narrower ratios keep the stock 3:2 record (code 3 would read as 1:1). Only the
 * serialized copy changes; the live context and the sensor data stay. The record is changed only when it has the
 * X70 layout exactly (version 1, the seven pairs equal, code 1, the JPEG size in the sensor's proportion); the
 * sensor size is taken from the record (the X70 checks its own 4936x3296), so a record that differs is left as it is.
 */
#include "x70mod.h"
#include "../../include/fm_picture_aspect.h"
#include "fm_aspect_bounds.h"
#include "fm_hook.h"

enum {
    RAFDATA_TAG = 0xc000, RAFDATA_LENGTH = 21984, RAFDATA_PAIRS = 0x10, RAFDATA_CODE = 0xd4,
    RAFDATA_JPEG_HEIGHT = 0x16f8, RAFDATA_JPEG_WIDTH = 0x16fc, RECORDS_MAX = 32,
};
volatile unsigned int xt20_raf_seen, xt20_raf_cropped;
volatile unsigned int xt20_raf_last[4];          /* tests: sensor width, height, crop width, height */

static unsigned int le32(const unsigned char *value)
{ return value[0] | value[1] << 8 | value[2] << 16 | (unsigned int)value[3] << 24; }
static void put_le32(unsigned char *value, unsigned int number)
{ value[0] = number; value[1] = number >> 8; value[2] = number >> 16; value[3] = number >> 24; }
static unsigned int be16(const unsigned char *value) { return value[0] << 8 | value[1]; }
static unsigned int be32(const unsigned char *value) { return be16(value) << 16 | be16(value + 2); }
static void put_pair(unsigned char *data, unsigned int pair, unsigned int width, unsigned int height)
{
    put_le32(data + RAFDATA_PAIRS + pair * 8, width);
    put_le32(data + RAFDATA_PAIRS + pair * 8 + 4, height);
}

/* The data of record `tag` with `length` bytes in the serialized buffer of `size` bytes, or 0. */
static unsigned char *field(unsigned char *tags, unsigned int size, unsigned int tag, unsigned int length)
{
    unsigned int count, at = 4, i;
    if (size < 4 || (count = be32(tags)) > RECORDS_MAX) return 0;
    for (i = 0; i < count && at + 4 <= size; ++i) {
        unsigned int id = be16(tags + at), n = be16(tags + at + 2);
        if (at + 4 + n > size) return 0;
        if (id == tag) return n == length ? tags + at + 4 : 0;
        at += 4 + n;
    }
    return 0;
}

/* The X70's aspect_rafdata, with the sensor size read from the record. */
static void aspect_rafdata(unsigned char *data, struct FM_PictureAspect aspect)
{
    struct FM_crop_rect crop, jpeg;
    unsigned int width = le32(data + RAFDATA_PAIRS), height = le32(data + RAFDATA_PAIRS + 4), pair,
        jpeg_height = le32(data + RAFDATA_JPEG_HEIGHT);
    if (data[3] != 1 || !width || !height || !le32(data + 4) || !le32(data + 8) || le32(data + 12) < le32(data + 4) ||
        data[RAFDATA_CODE] != 1 || le32(data + RAFDATA_JPEG_WIDTH) != jpeg_height * width / height) return;
    for (pair = 1; pair < 7; ++pair)
        if (le32(data + RAFDATA_PAIRS + pair * 8) != width ||
            le32(data + RAFDATA_PAIRS + pair * 8 + 4) != height) return;
    if (!FM_aspect_bounds(&crop, aspect.width, aspect.height, width, height, 2, 2) ||
        !FM_aspect_bounds(&jpeg, aspect.width, aspect.height, le32(data + RAFDATA_JPEG_WIDTH), jpeg_height, 16, 8) ||
        crop.height >= height) return;
    put_pair(data, 1, width, crop.height);
    put_pair(data, 4, width, crop.height);
    put_pair(data, 2, crop.width, crop.height);
    put_pair(data, 5, crop.width, crop.height);
    put_pair(data, 6, crop.width, crop.height);
    put_le32(data + RAFDATA_JPEG_HEIGHT, jpeg.height);
    put_le32(data + RAFDATA_JPEG_WIDTH, jpeg.width);
    data[RAFDATA_CODE] = 2;
    xt20_raf_last[0] = width; xt20_raf_last[1] = height; xt20_raf_last[2] = crop.width; xt20_raf_last[3] = crop.height;
    ++xt20_raf_cropped;
}

typedef int raf_tags_fn(void *destination, const void *source);
void metadata_write_raf_tags_hook_stock(void);   /* defined by FM_HOOK_ENTRY_ARGS below */

/* Stock serializes; then the RAFData copy takes the crop of an added wide ratio. */
int metadata_write_raf_tags_hook(unsigned int *args)
{
    unsigned char *tags = (unsigned char *)args[0], *data;
    struct FM_PictureAspect aspect = FM_PictureShape_aspect();
    int size = FM_ENTRY_ARGS_STOCK(metadata_write_raf_tags_hook, raf_tags_fn)((void *)args[0], (const void *)args[1]);
    args[0] = (unsigned int)size;
    ++xt20_raf_seen;
    /* Every added ratio here is a crop of the camera's 3:2 capture (16:9 and 1:1 included: still-crop), and the
     * record's code 1 below proves the camera shot 3:2; only 3:2 itself is left alone. */
    if (size <= 0 || !tags || aspect.width * 2u == aspect.height * 3u) return 1;
    data = field(tags, (unsigned int)size, RAFDATA_TAG, RAFDATA_LENGTH);
    if (data) aspect_rafdata(data, aspect);
    return 1;
}

FM_HOOK_ENTRY_ARGS(metadata_write_raf_tags, metadata_write_raf_tags_hook);
