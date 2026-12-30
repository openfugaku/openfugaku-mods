/* Host check of the X-Processor 4 encoder stages (lib/encoder/xp4/stages.c) with the stretched
 * still registered at boot: stage order, the main picture's window and Exif height, the preview
 * frame, a picture stock encodes again, and the windows that stay stock. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>
#include "fm_capture_geometry.h"
#include "fm_caches.h"
#include "fm_jpeg_stages.h"
#include "fm_memory_map.h"

enum { PITCH, X, Y, WIDTH, HEIGHT, SOURCE = 6, MEMORY_TYPE = 7, DESCRIPTOR_WORDS = 8 };
enum { MAIN_PITCH = 1216, MAIN_WIDTH = 1200, MAIN_HEIGHT = 1200, MAIN_STRIDE = MAIN_PITCH * 2,
       TALL_WIDTH = 1184, TALL_HEIGHT = 2400,
       PREVIEW_STRIDE = 640, MEMORY = 0x20000000, MEMORY_BYTES = 0x800000 };
/* Stock's encode request: its attempt count, and the channel whose first words are the descriptor. */
enum { REQUEST_WORDS = 0x100 / 4, ATTEMPT = 0x08 / 4, CHANNEL = 0xa0 / 4 };

volatile unsigned char ui_mode = 3, input_aspect[1] = {1};
static unsigned int stretch = 200, stock_fills;
static unsigned int record[0x2a8 / 4 + 1];
static unsigned char *plane;

int FM_StillJpeg_encodeStages(unsigned int *args);
void FM_StillJpeg_exifFillStages(unsigned int, unsigned int, unsigned int, unsigned int, unsigned int,
                                 unsigned int, unsigned int);

struct FM_CaptureFormatsGeometry FM_CaptureFormats_geometry(void)
{
    return (struct FM_CaptureFormatsGeometry){.zoom = 100, .desqueeze = (uint16_t)stretch};
}

int FM_Caches_transferEnclosing(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                                enum FM_CachesFlags flags)
{
    (void)storage; (void)kind;
    assert(bytes && flags == FM_CACHES_NONE);
    return 1;
}

/* The plane is mapped in place, in runs of 1 MiB; one page of it may be read-only. */
static unsigned int read_only;
int FM_MemoryMap_describe(const void *start, unsigned int bytes, struct FM_MemoryMapRun *out)
{
    unsigned int address = (unsigned int)(uintptr_t)start, run = 0x100000u - address % 0x100000u;
    if (run > bytes) run = bytes;
    *out = (struct FM_MemoryMapRun){
        .physical = address, .bytes = run, .mapped = address >= MEMORY && address < MEMORY + MEMORY_BYTES,
        .normal = 1, .readable = 1, .writable = !read_only || read_only < address || read_only - address >= run};
    return 1;
}

void exif_record_fill(unsigned int context, unsigned int a1, unsigned int a2, unsigned int target,
                      unsigned int a4, unsigned int a5, unsigned int a6)
{
    assert(context == 1 && a1 == 2 && a2 == 3 && a4 == 5 && a5 == 6 && a6 == 7);
    (void)target;
    ++stock_fills;
}

/* A crop before the stretch, and what the last stage finds. */
static unsigned int seen_height, seen_exif;
static void crop(unsigned int *descriptor)
{
    if (descriptor[WIDTH] == MAIN_WIDTH && descriptor[HEIGHT] == MAIN_HEIGHT) descriptor[Y] = 80, descriptor[HEIGHT] = 1040;
}
static void crop_dimensions(unsigned int *width, unsigned int *height) { (void)width; *height = 1040; }
static void last(unsigned int *descriptor) { seen_height = descriptor[HEIGHT]; }
static void last_dimensions(unsigned int *width, unsigned int *height) { (void)width; seen_exif = *height; }
static const struct FM_StillJpegStage crop_stage = {crop, crop_dimensions};
static const struct FM_StillJpegStage last_stage = {last, last_dimensions}, empty_stage, extra_stage;

static void attempt(unsigned int *descriptor, unsigned int number)
{
    unsigned int *request = (unsigned int *)(plane + MEMORY_BYTES) - REQUEST_WORDS, *low = request + CHANNEL;
    unsigned int args[4] = {(unsigned int)(uintptr_t)low};
    request[ATTEMPT] = number;
    memcpy(low, descriptor, DESCRIPTOR_WORDS * sizeof *low);
    assert(FM_StillJpeg_encodeStages(args) == 0);
    memcpy(descriptor, low, DESCRIPTOR_WORDS * sizeof *low);
}

static void encode(unsigned int *descriptor) { attempt(descriptor, 1); }

/* Stock encodes the picture twice more: the window and the pixels stay as the first encode left them. */
static void repeat(const unsigned int *encoded)
{
    static unsigned char pixels[MEMORY_BYTES - 0x1000];
    unsigned int work[DESCRIPTOR_WORDS], number;
    memcpy(pixels, plane, sizeof pixels);
    memcpy(work, encoded, sizeof work);
    for (number = 2; number <= 3; ++number) {
        attempt(work, number);
        assert(!memcmp(work, encoded, sizeof work) && !memcmp(pixels, plane, sizeof pixels));
    }
}

static unsigned int exif_height(void)
{
    unsigned char *target = plane + MEMORY_BYTES - 0x1000;
    record[0x2a0 / 4] = MAIN_WIDTH;
    record[0x2a4 / 4] = MAIN_HEIGHT;
    memcpy(target, record, sizeof record);
    FM_StillJpeg_exifFillStages(1, 2, 3, MEMORY + MEMORY_BYTES - 0x1000, 5, 6, 7);
    memcpy(record, target, sizeof record);
    assert(record[0x2a0 / 4] == MAIN_WIDTH);
    return record[0x2a4 / 4];
}

int main(void)
{
    unsigned int row;
    unsigned int main_picture[DESCRIPTOR_WORDS] = {MAIN_PITCH, 0, 0, MAIN_WIDTH, MAIN_HEIGHT, 0, MEMORY, 0};
    unsigned int preview[DESCRIPTOR_WORDS] = {320, 0, 0, 320, 240, 0, MEMORY, 0};
    unsigned int tall[DESCRIPTOR_WORDS] = {MAIN_PITCH, 0, 0, TALL_WIDTH, TALL_HEIGHT, 0, MEMORY, 0};
    unsigned int thumbnail[DESCRIPTOR_WORDS] = {160, 0, 0, 160, 120, 0, MEMORY, 0};
    unsigned int work[DESCRIPTOR_WORDS];
    /* The descriptor holds 32-bit addresses. */
    plane = mmap((void *)MEMORY, MEMORY_BYTES, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    assert(plane == (void *)MEMORY);

    /* Registered out of order, after the stretch: priority decides. */
    assert(FM_StillJpeg_registerStage(&last_stage, 400) && FM_StillJpeg_registerStage(&crop_stage, 100));
    assert(FM_StillJpeg_registerStage(&crop_stage, 100) && !FM_StillJpeg_registerStage(0, 1));
    assert(FM_StillJpeg_registerStage(&empty_stage, 100) && !FM_StillJpeg_registerStage(&extra_stage, 1));

    /* 2.00X: the crop's rows, two by two, in its own first rows. */
    for (row = 0; row < MAIN_HEIGHT; ++row) memset(plane + row * MAIN_STRIDE, row / 2 & 0xff, MAIN_STRIDE);
    memcpy(work, main_picture, sizeof work);
    encode(work);
    assert(work[Y] == 80 && work[HEIGHT] == 520 && work[WIDTH] == MAIN_WIDTH && seen_height == 520);
    for (row = 0; row < 520; ++row) assert(plane[(80 + row) * MAIN_STRIDE] == ((40 + row) & 0xff));
    assert(plane[79 * MAIN_STRIDE] == 39 && plane[(80 + 520) * MAIN_STRIDE] == 300 % 256);
    assert(exif_height() == 520 && seen_exif == 520 && stock_fills == 1);
    repeat(work);

    /* A reduced height that a second reduction would take too, and that is another photo's full height. A
     * repeat leaves it also with another factor chosen since; the next photos are each reduced once. */
    memcpy(work, tall, sizeof work);
    encode(work);
    assert(work[Y] == 0 && work[HEIGHT] == TALL_HEIGHT / 2);
    repeat(work);
    stretch = 150;
    repeat(work);
    stretch = 200;
    memcpy(work, tall, sizeof work);
    encode(work);
    assert(work[HEIGHT] == TALL_HEIGHT / 2);
    memcpy(work, tall, sizeof work);
    work[HEIGHT] = TALL_HEIGHT / 2;
    encode(work);
    assert(work[HEIGHT] == TALL_HEIGHT / 4);
    /* OFF at the first encode, chosen before the repeat: the photo stays whole. */
    stretch = 100;
    memcpy(work, tall, sizeof work);
    encode(work);
    stretch = 200;
    repeat(work);
    assert(work[HEIGHT] == TALL_HEIGHT);

    /* The stock preview: rows 13..225 averaged, centered, bars black. */
    memset(plane, 0x11, 240 * PREVIEW_STRIDE);
    memset(plane + 13 * PREVIEW_STRIDE, 0x55, 213 * PREVIEW_STRIDE);
    memcpy(work, preview, sizeof work);
    encode(work);
    assert(!memcmp(work, preview, sizeof work));
    for (row = 0; row < 240; ++row) {
        const unsigned char *pixels = plane + row * PREVIEW_STRIDE;
        if (row >= 66 && row < 66 + 107) assert(pixels[0] == 0x55 && pixels[3] == 0x55);
        else assert(pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 128 && pixels[3] == 128);
    }
    repeat(work);
    /* A preview already cropped is reduced in place, in steps of 8. */
    memcpy(work, preview, sizeof work);
    work[Y] = 59, work[HEIGHT] = 120;
    encode(work);
    assert(work[Y] == 59 && work[HEIGHT] == 64);
    repeat(work);

    /* Stock: the thumbnail, a tiled plane, a source the CPU cannot rewrite, a native 16:9 preview. */
    memcpy(work, thumbnail, sizeof work);
    encode(work);
    assert(!memcmp(work, thumbnail, sizeof work));
    memcpy(work, main_picture, sizeof work);
    work[MEMORY_TYPE] = 1;
    encode(work);
    assert(work[HEIGHT] == 1040);
    memcpy(work, main_picture, sizeof work);
    work[SOURCE] = 0x1000;
    encode(work);
    assert(work[HEIGHT] == 1040);
    memcpy(work, main_picture, sizeof work);
    read_only = MEMORY + 1000 * MAIN_STRIDE;
    encode(work);
    assert(work[HEIGHT] == 1040);
    read_only = 0;
    memset(plane, 0x11, 240 * PREVIEW_STRIDE);
    input_aspect[0] = 2;
    memcpy(work, preview, sizeof work);
    encode(work);
    assert(plane[0] == 0x11 && !memcmp(work, preview, sizeof work));

    /* No factor, or outside REC. */
    stretch = 100;
    memcpy(work, main_picture, sizeof work);
    encode(work);
    assert(work[HEIGHT] == 1040 && exif_height() == 1040);
    stretch = 200, ui_mode = 4;
    memcpy(work, main_picture, sizeof work);
    encode(work);
    assert(work[HEIGHT] == 1040);
    return 0;
}
