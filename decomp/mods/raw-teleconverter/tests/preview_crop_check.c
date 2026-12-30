/* Host check for the preview MakerNote crop fields. The fixture matches the
 * stock X70 preview: 1920x1280, 808-byte FUJIFILM MakerNote, 49 entries with
 * 0x1430 as the trailing zero block. */
#include "fm_crop_jpeg.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 1920
#define HEIGHT 1280
#define NOTE_SIZE 808
#define NOTE_COUNT 49
#define NOTE_OFFSET_IN_JPEG 56 /* SOI + APP1 header + Exif header + TIFF IFD0 */
#define BUFFER_SIZE 4096

static const unsigned char serial[48] =
    "FC  B2822975     00000000000000000000000000CAFE";
static unsigned char padding[129];

static void put16le(unsigned char *at, unsigned int value)
{ at[0] = value; at[1] = value >> 8; }
static void put32le(unsigned char *at, unsigned int value)
{ at[0] = value; at[1] = value >> 8; at[2] = value >> 16; at[3] = value >> 24; }
static void put16be(unsigned char *at, unsigned int value)
{ at[0] = value >> 8; at[1] = value; }

static unsigned int get16le(const unsigned char *at)
{ return at[0] | (unsigned int)at[1] << 8; }
static unsigned int get32le(const unsigned char *at)
{ return at[0] | (unsigned int)at[1] << 8 | (unsigned int)at[2] << 16 | (unsigned int)at[3] << 24; }

static unsigned int element_size(unsigned int type, unsigned int count)
{
    unsigned int width = 1;
    if (type == 3 || type == 8) width = 2;
    else if (type == 4 || type == 9 || type == 11) width = 4;
    else if (type == 5 || type == 10 || type == 12) width = 8;
    return width * count;
}

static void add_entry(unsigned char *note, unsigned int *cursor, unsigned int *data,
                      unsigned int tag, unsigned int type, unsigned int count,
                      const unsigned char *value)
{
    unsigned int size = element_size(type, count);
    put16le(note + *cursor, tag);
    put16le(note + *cursor + 2, type);
    put32le(note + *cursor + 4, count);
    if (size <= 4) {
        memcpy(note + *cursor + 8, value, size);
    } else {
        put32le(note + *cursor + 8, *data);
        memcpy(note + *data, value, size);
        *data += size;
    }
    *cursor += 12;
}

static unsigned int build_jpeg(unsigned char *jpeg)
{
    unsigned char note[NOTE_SIZE], inline_value[8] = {0}, *sof;
    unsigned int cursor = 14, data = 12 + 2 + NOTE_COUNT * 12 + 4, index, length = 17;
    memset(jpeg, 0, BUFFER_SIZE);
    memset(note, 0, sizeof note);
    memcpy(note, "FUJIFILM", 8);
    put32le(note + 8, 12);
    put16le(note + 12, NOTE_COUNT);
    memcpy(inline_value, "0130", 4);
    add_entry(note, &cursor, &data, 0x0000, 7, 4, inline_value);
    memset(inline_value, 0, sizeof inline_value);
    add_entry(note, &cursor, &data, 0x0010, 2, sizeof serial, serial);
    memcpy(inline_value, "NORMAL \0", 8);
    add_entry(note, &cursor, &data, 0x1000, 2, 8, inline_value);
    memset(inline_value, 0, sizeof inline_value);
    add_entry(note, &cursor, &data, 0x100a, 9, 2, inline_value);
    add_entry(note, &cursor, &data, 0x1011, 10, 1, inline_value);
    put32le(inline_value, 16);
    add_entry(note, &cursor, &data, 0x1044, 4, 1, inline_value);
    put16le(inline_value, 0);
    add_entry(note, &cursor, &data, 0x1050, 3, 1, inline_value);
    memset(inline_value, 0, sizeof inline_value);
    add_entry(note, &cursor, &data, 0x1430, 7, sizeof padding, padding);
    for (index = 0; index < 41; ++index)
        add_entry(note, &cursor, &data, 0x2000 + index, 3, 1, inline_value);
    put32le(note + cursor, 0);
    assert(data == 807);

    memcpy(jpeg, "\xff\xd8", 2);
    memcpy(jpeg + 2, "\xff\xe1", 2);
    put16be(jpeg + 4, 8 + 44 + NOTE_SIZE);
    memcpy(jpeg + 6, "Exif\0\0", 6);
    memcpy(jpeg + 12, "II\x2a\0", 4);
    put32le(jpeg + 16, 8);
    put16le(jpeg + 20, 1);
    put16le(jpeg + 22, 0x8769);
    put16le(jpeg + 24, 4);
    put32le(jpeg + 26, 1);
    put32le(jpeg + 30, 26);
    put32le(jpeg + 34, 0);
    put16le(jpeg + 38, 1);
    put16le(jpeg + 40, 0x927c);
    put16le(jpeg + 42, 7);
    put32le(jpeg + 44, NOTE_SIZE);
    put32le(jpeg + 48, 44);
    put32le(jpeg + 52, 0);
    memcpy(jpeg + NOTE_OFFSET_IN_JPEG, note, NOTE_SIZE);

    sof = jpeg + NOTE_OFFSET_IN_JPEG + NOTE_SIZE;
    memcpy(sof, "\xff\xc0", 2);
    put16be(sof + 2, length);
    sof[4] = 8;
    put16be(sof + 5, HEIGHT);
    put16be(sof + 7, WIDTH);
    sof[9] = 3;
    sof[10] = 1; sof[11] = 0x22; sof[12] = 0;
    sof[13] = 2; sof[14] = 0x11; sof[15] = 1;
    sof[16] = 3; sof[17] = 0x11; sof[18] = 1;
    memcpy(sof + length, "\xff\xd9", 2);
    return NOTE_OFFSET_IN_JPEG + NOTE_SIZE + length + 2;
}

static unsigned char *entry(unsigned char *note, unsigned int tag)
{
    unsigned int count = get16le(note + 12), index;
    for (index = 0; index < count; ++index) {
        unsigned char *row = note + 14 + index * 12;
        if (get16le(row) == tag) return row;
    }
    return 0;
}

static const unsigned char *note_value(const unsigned char *note, const unsigned char *row)
{
    unsigned int size = element_size(get16le(row + 2), get32le(row + 4));
    return size <= 4 ? row + 8 : note + get32le(row + 8);
}

static void expect_crop(unsigned char *note, unsigned int left, unsigned int top,
                        unsigned int width, unsigned int height)
{
    unsigned char *mode = entry(note, 0x104d), *flag = entry(note, 0x1051);
    unsigned char *corner = entry(note, 0x1052), *size = entry(note, 0x1053);
    assert(mode && flag && corner && size);
    assert(get16le(mode + 2) == 3 && get32le(mode + 4) == 1 && get16le(mode + 8) == 8);
    assert(get16le(flag + 2) == 1 && get32le(flag + 4) == 1 && flag[8] == 1);
    assert(get16le(corner + 2) == 4 && get32le(corner + 4) == 2);
    assert(get16le(size + 2) == 4 && get32le(size + 4) == 2);
    assert(get32le(note_value(note, corner)) == left);
    assert(get32le(note_value(note, corner) + 4) == top);
    assert(get32le(note_value(note, size)) == width);
    assert(get32le(note_value(note, size) + 4) == height);
}

static void expect_sorted(unsigned char *note)
{
    unsigned int count = get16le(note + 12), index, previous = 0;
    assert(count == NOTE_COUNT + 4);
    for (index = 0; index < count; ++index) {
        unsigned int tag = get16le(note + 14 + index * 12);
        assert(index == 0 || tag > previous);
        previous = tag;
    }
    assert(get32le(note + 14 + count * 12) == 0);
}

static void expect_padding_fits(unsigned char *note)
{
    unsigned char *block = entry(note, 0x1430);
    assert(block);
    assert(get16le(block + 2) == 7);
    assert(get32le(block + 4) <= sizeof padding);
    assert(get32le(block + 8) + get32le(block + 4) <= NOTE_SIZE);
}

static int write_zoom(unsigned char *jpeg, unsigned int size, unsigned int numerator, unsigned int denominator)
{
    const struct FM_capture_crop capture = {numerator, denominator, 3, 2};
    struct FM_crop_rectangle crop;
    return FM_capture_crop_bounds(&capture, 4896, 3264, &crop) &&
        FM_capture_crop_write_jpeg(jpeg, size, &crop, 1, 1);
}

static void check_aspect_metadata(void)
{
    unsigned char jpeg[BUFFER_SIZE];
    unsigned int size;
    struct FM_capture_crop capture = {1, 1, 65, 24};
    struct FM_crop_rectangle crop;
    unsigned char *note = jpeg + NOTE_OFFSET_IN_JPEG;
    size = build_jpeg(jpeg);
    assert(FM_capture_crop_bounds(&capture, 4896, 3264, &crop));
    assert(FM_capture_crop_write_jpeg(jpeg, size, &crop, 0, 1));
    assert(get16le(entry(note, 0x104d) + 8) == 0);
    assert(entry(note, 0x1051)[8] == 1);
    assert(get32le(note_value(note, entry(note, 0x1052))) == 0);
    assert(get32le(note_value(note, entry(note, 0x1052)) + 4) == 286);
    assert(get32le(note_value(note, entry(note, 0x1053))) == 1920);
    assert(get32le(note_value(note, entry(note, 0x1053)) + 4) == 708);
    /* The rendered JPEG describes the same crop, with CropFlag=0. */
    size = build_jpeg(jpeg);
    assert(FM_capture_crop_write_jpeg(jpeg, size, &crop, 0, 0));
    assert(entry(note, 0x1051)[8] == 0);
    /* Combined zoom/aspect uses the composed rectangle, not zoom alone. */
    capture.zoom_numerator = 3920; capture.zoom_denominator = 4896;
    assert(FM_capture_crop_bounds(&capture, 4896, 3264, &crop));
    assert(FM_capture_crop_write_jpeg(jpeg, size, &crop, 1, 1));
    assert(get16le(entry(note, 0x104d) + 8) == 8);
    assert(get32le(note_value(note, entry(note, 0x1052))) == 192);
    assert(get32le(note_value(note, entry(note, 0x1052)) + 4) == 357);
    assert(get32le(note_value(note, entry(note, 0x1053))) == 1536);
    assert(get32le(note_value(note, entry(note, 0x1053)) + 4) == 566);
}

static void check_rendered_exif_header(void)
{
    unsigned char jpeg[BUFFER_SIZE];
    unsigned int size = build_jpeg(jpeg);
    const struct FM_capture_crop capture = {1, 1, 4, 3};
    struct FM_crop_rectangle crop;
    unsigned char *note;
    /* Add serialized PixelX/YDimension rows; keep the MakerNote bytes. */
    memmove(jpeg + 80, jpeg + 56, size - 56);
    put16le(jpeg + 38, 3); put32le(jpeg + 48, 68);
    put16le(jpeg + 52, 0xa002); put16le(jpeg + 54, 4);
    put32le(jpeg + 56, 1); put32le(jpeg + 60, WIDTH);
    put16le(jpeg + 64, 0xa003); put16le(jpeg + 66, 4);
    put32le(jpeg + 68, 1); put32le(jpeg + 72, HEIGHT);
    put32le(jpeg + 76, 0);
    /* APP1 length is pending, and no SOF bytes are in this explicit span. */
    put16be(jpeg + 4, 0);
    assert(FM_capture_crop_bounds(&capture, 4896, 3264, &crop));
    assert(FM_capture_crop_write_exif_header(jpeg, 80 + NOTE_SIZE, &crop, 0, 0));
    note = jpeg + 80;
    assert(entry(note, 0x1051)[8] == 0);
    assert(get32le(note_value(note, entry(note, 0x1052))) == 107);
    assert(get32le(note_value(note, entry(note, 0x1053))) == 1706);
    assert(!FM_capture_crop_write_exif_header(jpeg, 20, &crop, 0, 0));
    {
        unsigned char original[BUFFER_SIZE];
        /* A completed main JPEG can have different dimensions from those
         * serialized by stock before its primary compression finished. */
        assert(FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 3920, 2608, 0, 0, 100));
        assert(get32le(jpeg + 60) == 3920 && get32le(jpeg + 72) == 2608);
        memcpy(original, jpeg, sizeof original);
        assert(!FM_capture_crop_set_exif_output(jpeg, 20, 2736, 1824, 0, 0, 100));
        assert(!FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 0, 1824, 0, 0, 100));
        assert(!FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 2736, 65536, 0, 0, 100));
        assert(memcmp(original, jpeg, sizeof original) == 0);
        assert(!FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 2736, 1824, 3920, 2600, 100));
        assert(memcmp(original, jpeg, sizeof original) == 0);
        assert(FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 2736, 1824, 3920, 2608, 100));
        assert(get32le(jpeg + 60) == 2736 && get32le(jpeg + 72) == 1824);
        /* Use the first directory entry as the optional focal length. */
        {
            unsigned char copy[BUFFER_SIZE];
            const unsigned int factors[] = {100, 125, 140, 160, 200};
            const unsigned int expected[] = {27, 34, 38, 43, 54};
            for (unsigned int i = 0; i < 5; ++i) {
                memcpy(copy, jpeg, sizeof copy);
                put16le(copy + 40, 0xa405);
                put16le(copy + 42, 3);
                put32le(copy + 44, 1);
                put32le(copy + 48, 0xabe0001b);
                assert(FM_capture_crop_set_exif_output(copy, 80, 1368, 912, 2736, 1824, factors[i]));
                assert(get32le(copy + 48) == 0xabe00000 + expected[i]);
                assert(!FM_capture_crop_set_exif_output(copy, 80, 1368, 912, 2736, 1824, factors[i]));
                assert(get32le(copy + 48) == 0xabe00000 + expected[i]);
            }
            for (unsigned int i = 0; i < 4; ++i) {
                memcpy(copy, jpeg, sizeof copy);
                put16le(copy + 40, 0xa405);
                put16le(copy + 42, i == 0 ? 4 : 3);
                put32le(copy + 44, i == 1 ? 2 : 1);
                unsigned int mm = i == 2 ? 0 : i == 3 ? 40000 : 27;
                put32le(copy + 48, mm);
                assert(FM_capture_crop_set_exif_output(copy, 80, 1368, 912, 2736, 1824, 200));
                assert(get32le(copy + 48) == mm);
            }
        }
        /* A bad Y row must not partially update X. */
        put16le(jpeg + 66, 3);
        memcpy(original, jpeg, sizeof original);
        assert(!FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 2736, 1824, 0, 0, 100));
        assert(memcmp(original, jpeg, sizeof original) == 0);
        put16le(jpeg + 66, 4);
        put32le(jpeg + 68, 2);
        memcpy(original, jpeg, sizeof original);
        assert(!FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 2736, 1824, 0, 0, 100));
        assert(memcmp(original, jpeg, sizeof original) == 0);
        put32le(jpeg + 68, 1);
        put32le(jpeg + 30, 0xffffffffu);
        memcpy(original, jpeg, sizeof original);
        assert(!FM_capture_crop_set_exif_output(jpeg, 80 + NOTE_SIZE, 2736, 1824, 0, 0, 100));
        assert(memcmp(original, jpeg, sizeof original) == 0);
    }
}

static void check_stock_preview(void)
{
    unsigned char jpeg[BUFFER_SIZE], original[BUFFER_SIZE];
    unsigned char *note = jpeg + NOTE_OFFSET_IN_JPEG;
    unsigned int size = build_jpeg(jpeg), index;
    memcpy(original, jpeg, size);
    assert(size < BUFFER_SIZE);
    assert(entry(note, 0x104d) == 0 && entry(note, 0x1051) == 0);
    assert(entry(note, 0x1052) == 0 && entry(note, 0x1053) == 0);

    assert(write_zoom(jpeg, size, 3920, 4896) == 1);
    expect_sorted(note);
    expect_crop(note, 192, 128, 1536, 1024);
    expect_padding_fits(note);
    for (index = 0; index < size; ++index)
        if (index < NOTE_OFFSET_IN_JPEG || index >= NOTE_OFFSET_IN_JPEG + NOTE_SIZE)
            assert(jpeg[index] == original[index]);
    assert(get32le(entry(note, 0x1044) + 8) == 16);
    assert(get16le(entry(note, 0x1050) + 8) == 0);
    assert(memcmp(note_value(note, entry(note, 0x0010)), serial, sizeof serial) == 0);
    assert(memcmp(note_value(note, entry(note, 0x1000)), "NORMAL \0", 8) == 0);
    assert(entry(note, 0x2000) && entry(note, 0x2028));

    assert(write_zoom(jpeg, size, 2744, 4896) == 1);
    expect_sorted(note);
    expect_crop(note, 422, 282, 1076, 716);
    expect_padding_fits(note);
    assert(memcmp(note_value(note, entry(note, 0x0010)), serial, sizeof serial) == 0);

    assert(write_zoom(jpeg, size, 4896, 4896) == 0);
    assert(write_zoom(jpeg, size, 0, 4896) == 0);
}

static void check_rejects_malformed(void)
{
    unsigned char jpeg[BUFFER_SIZE];
    unsigned int size = build_jpeg(jpeg);
    assert(write_zoom(jpeg, 2, 3920, 4896) == 0);
    assert(write_zoom(jpeg, 100, 3920, 4896) == 0);
    jpeg[0] = 0;
    assert(write_zoom(jpeg, size, 3920, 4896) == 0);
    jpeg[0] = 0xff;
    put32le(jpeg + 48, NOTE_SIZE + 400);
    assert(write_zoom(jpeg, size, 3920, 4896) == 0);
}

static unsigned char *read_file(const char *path, unsigned int *size)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long length;
    assert(file);
    fseek(file, 0, SEEK_END);
    length = ftell(file);
    fseek(file, 0, SEEK_SET);
    assert(length > 0);
    data = malloc((size_t)length);
    assert(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    fclose(file);
    *size = (unsigned int)length;
    return data;
}

int main(int argc, char **argv)
{
    check_stock_preview();
    check_aspect_metadata();
    check_rendered_exif_header();
    check_rejects_malformed();
    if (argc == 4) {
        unsigned int size;
        unsigned char *data = read_file(argv[1], &size);
        FILE *file;
        assert(write_zoom(data, size, (unsigned int)atoi(argv[2]),
                                        (unsigned int)atoi(argv[3])) == 1);
        file = fopen("preview-crop.jpg", "wb");
        assert(file && fwrite(data, 1, size, file) == size);
        fclose(file);
        free(data);
    }
    puts("preview crop ok");
    return 0;
}

