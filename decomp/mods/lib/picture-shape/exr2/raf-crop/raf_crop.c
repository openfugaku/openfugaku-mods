#include "../../include/fm_picture_aspect.h"
#include "../../include/target/fm_picture_aspect_provider.h"
#include "fm_aspect_bounds.h"
#include "fm_capture_crop_target.h"
#include "fm_event.h"
#include "fm_raf_metadata.h"

/* RAFData (0xC000) is a serialized copy of the capture context. The
 * checked V1 and V3 formats place their sensor, crop and JPEG fields at
 * different offsets. V3 also carries a geometry marker and model header.
 * Unknown formats retain their native block and still receive the standard
 * aspect hint. */
struct rafdata_layout {
    unsigned int sensor, pairs, code, jpeg_height, code_bytes;
};
static const struct rafdata_layout rafdata_v1 = {4, 0x10, 0xd4, 0x16f8, 1};
static const struct rafdata_layout rafdata_v3 = {8, 0x14, 0xe0, 0x1714, 4};
/* X100T 1.11 V1 (header 0x01530000): the X70's sensor, crop pair and code
 * offsets, with the JPEG height/width at 0x1388 (L/M/S 3264x4896,
 * 2304x3456, 1664x2496 in emulator RAFs, 2026-12-20). */
static const struct rafdata_layout rafdata_v1_x100t = {4, 0x10, 0xd4, 0x1388, 1};
static unsigned int le32(const unsigned char *value)
{ return value[0] | value[1] << 8 | value[2] << 16 | (unsigned int)value[3] << 24; }
static void put_le32(unsigned char *value, unsigned int number)
{ value[0] = number; value[1] = number >> 8; value[2] = number >> 16; value[3] = number >> 24; }
static const struct rafdata_layout *rafdata_layout_for(const unsigned char *data)
{
    unsigned int header = le32(data);
    if (header == 0x01530000u) return &rafdata_v1_x100t;
    if (data[3] == 1) return &rafdata_v1;
    if ((header == 0x03560000u || header == 0x03550000u) &&
        le32(data + 4) == 0x53545257u) return &rafdata_v3;
    return 0;
}
static void put_pair(unsigned char *data, unsigned int pairs, unsigned int pair,
                     unsigned int width, unsigned int height)
{
    put_le32(data + pairs + pair * 8, width);
    put_le32(data + pairs + pair * 8 + 4, height);
}

/* Write the crop the way stock writes 16:9 (letterbox, code 2). On the tested X70, Lightroom
 * draws a fixed ratio from the code, not the pairs: 2 is always 16:9 and 3
 * always 1:1. A 16:9 box is a loose crop of a wider
 * shot, but 1:1 would cut into a 4:3, 5:4 or 7:6 frame, so narrower
 * aspects keep the stock 3:2 record. Only the serialized copy changes; the live context,
 * the sensor data and the 3:2 native capture stay as they were. The EXR II
 * RAW CONVERSION importers (X70 0x011de3f4, X-E2 0x011f94c4, X-E2S
 * 0x012082a0) require exactly ten records and read the tenth as RAFData,
 * copying these fields into the develop state; the emulator develops the
 * rewritten X70 and X-E2 records to the cropped JPEG size. Desktop reader
 * behavior on the V3 bodies remains unqualified. */
static void aspect_rafdata(unsigned char *data, struct FM_PictureAspect aspect)
{
    const struct rafdata_layout *layout = rafdata_layout_for(data);
    struct FM_crop_rect crop, jpeg;
    unsigned int width, height, pair, jpeg_height, jpeg_width, code;
    if (!layout) return;
    width = le32(data + layout->pairs);
    height = le32(data + layout->pairs + 4);
    jpeg_height = le32(data + layout->jpeg_height);
    jpeg_width = le32(data + layout->jpeg_height + 4);
    code = layout->code_bytes == 1 ? data[layout->code] : le32(data + layout->code);
    if (le32(data + layout->sensor) != 4936 ||
        le32(data + layout->sensor + 4) != 3296 ||
        le32(data + layout->sensor + 8) != 4944 || code != 1 || !height ||
        jpeg_width != jpeg_height * width / height) return;
    for (pair = 1; pair < 7; ++pair)
        if (le32(data + layout->pairs + pair * 8) != width ||
            le32(data + layout->pairs + pair * 8 + 4) != height) return;
    if (!FM_aspect_bounds(&crop, aspect.width, aspect.height, width, height, 2, 2) ||
        !FM_aspect_bounds(&jpeg, aspect.width, aspect.height, jpeg_width, jpeg_height, 16, 8) ||
        crop.height >= height) return;
    put_pair(data, layout->pairs, 1, width, crop.height);
    put_pair(data, layout->pairs, 4, width, crop.height);
    put_pair(data, layout->pairs, 2, crop.width, crop.height);
    put_pair(data, layout->pairs, 5, crop.width, crop.height);
    put_pair(data, layout->pairs, 6, crop.width, crop.height);
    put_le32(data + layout->jpeg_height, jpeg.height);
    put_le32(data + layout->jpeg_height + 4, jpeg.width);
    if (layout->code_bytes == 1) data[layout->code] = 2;
    else put_le32(data + layout->code, 2);
}

/* The tenth record of the stock directory, RAFData (0xC000), of any length. */
static unsigned char *rafdata_field(unsigned char *tags, int size)
{
    unsigned int count, index, cursor = 4, length;
    if (size < 4) return 0;
    count = (unsigned int)tags[0] << 24 | tags[1] << 16 | tags[2] << 8 | tags[3];
    for (index = 0; index < count; ++index) {
        if (cursor + 4 > (unsigned int)size) return 0;
        length = FM_PictureMetadata_read16(tags + cursor + 2);
        if (cursor + 4 + length > (unsigned int)size) return 0;
        if (index == count - 1 && FM_PictureMetadata_read16(tags + cursor) == 0xc000)
            return cursor + 4 + length == (unsigned int)size ? tags + cursor + 4 : 0;
        cursor += 4 + length;
    }
    return 0;
}

static bool stock_aspect(struct FM_PictureAspect aspect)
{
    return FM_PictureAspect_native(aspect) != FM_CAMERA_ASPECT_3_2 || FM_PictureAspect_equal(aspect, 3, 2);
}

/* Keep the stock ten-record directory, which every EXR II RAW CONVERSION
 * importer requires, and record a wide added ratio in RAFData itself. */
static int aspect_raf(unsigned char *tags, int size)
{
    struct FM_capture_crop capture;
    unsigned char *data = rafdata_field(tags, size);
    struct FM_PictureAspect aspect;
    if (!data) return size;
    FM_capture_crop_current(&capture);
    aspect = (struct FM_PictureAspect){capture.aspect_width, capture.aspect_height};
    if (capture.zoom_numerator >= capture.zoom_denominator &&
        aspect.width && aspect.height && !stock_aspect(aspect))
        aspect_rafdata(data, aspect);
    return size;
}
static struct FM_RafTransform aspect_transform = { aspect_raf, 0 };
static void aspect_raf_start(void) { FM_PictureMetadata_registerRaf(&aspect_transform); }
FM_ON(FM_BootScreenOn, aspect_raf_start);
