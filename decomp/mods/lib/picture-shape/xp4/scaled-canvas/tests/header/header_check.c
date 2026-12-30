/* The decision at a file's header, and the picture that follows it: every kind of header the camera makes
 * for a photo's JPEG gets the border, and no other. test_still_header.py checks the kinds against the firmware. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../capture.c"
#include "xpp_osd_layout.h"

enum { FINISHED = 0, ORDINARY = 1, RAF = 2, TIFF = 4, TIFF_PREVIEW = 5 };
enum { PLANE = 0xc0000000, FINISHED_PLANE = 0x8c000000, WIDTH = 6240, HEIGHT = 4160, PITCH = 6256, SMALL = 0x30000000 };

unsigned char input_cont_mode;
static struct FM_PictureBorder border;
static bool asked(struct FM_PictureBorder *out)
{
    *out = border;
    return border.percent != 0;
}
static unsigned int stamps;
enum { CONTEXTS = 6 };          /* photos in work side by side; most checks use the first */
static unsigned char tags[0x4000] __attribute__((aligned(8))), contexts[CONTEXTS][0x5000] __attribute__((aligned(8)));
static unsigned char *context = contexts[0];
static bool refused;            /* lib/still-passes does not take the plane */

void photo_header_stamp(uintptr_t still, uintptr_t record)
{
    assert(still == (uintptr_t)context && record == (uintptr_t)tags);
    ++stamps;
}
bool FM_StillPlaneAccepted(const FM_StillPlaneWindow *plane)
{
    assert(plane->stride == 2 * PITCH && !plane->window.x && !plane->window.y && plane->window.width == WIDTH &&
           plane->window.height == HEIGHT && plane->address);
    return !refused;
}
bool FM_StillSourceOf(const FM_StillShot *shot, FM_StillSource *source)
{
    *source = *(const FM_StillSource *)shot->source;
    return source->plane.address != 0;
}
static FM_StillRect encoded;    /* what the encoder reads after the pass */
void FM_StillSourceNarrow(const FM_StillSource *source, FM_StillRect window)
{
    assert(source->encode == contexts);
    encoded = window;
}

bool FM_PictureShape_lanesOpen(const struct FM_crop_layout *layout)
{
    (void)layout;
    return false;
}
enum lanes_step FM_PictureShape_lanesDraw(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma)
{
    (void)pixels, (void)pitch, (void)layout, (void)luma;
    return LANES_FAILED;
}
void FM_PictureShape_lanesClose(void) {}
bool FM_PictureShape_engineOpen(const struct FM_crop_layout *layout)
{
    (void)layout;
    return false;
}
enum engine_step FM_PictureShape_engineDraw(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma)
{
    (void)pixels, (void)pitch, (void)layout, (void)luma;
    return ENGINE_FAILED;
}
void FM_PictureShape_engineClose(void) {}
static struct { bool off, stuck; enum around_step step; unsigned int drawn; } engine;
bool FM_PictureShape_engineUsable(void) { return !engine.off; }
void FM_PictureShape_aroundOpen(void) {}
bool FM_PictureShape_aroundStuck(void) { return engine.stuck; }
enum around_step FM_PictureShape_aroundDraw(const void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma,
                                            void *canvas, size_t canvas_pitch, size_t canvas_bytes)
{
    (void)pixels, (void)pitch, (void)luma, (void)canvas;
    assert(canvas_pitch * layout->window.height == canvas_bytes);
    ++engine.drawn;
    return engine.step;
}

static unsigned int *size(void)
{
    return (unsigned int *)(void *)(tags + TAGS_TO_RECORD + RECORD_WIDTH);
}

/* The planes stock's context names: `address` at `offset`, and others that this header does not mean. */
static void planes_at(unsigned int offset, unsigned int address)
{
    static const unsigned int offsets[] = {CONTEXT_PLANE, CONTEXT_FIRST_PLANE, CONTEXT_SMALL_PLANE};
    for (unsigned int i = 0; i < 3; ++i) {
        const struct plane_descriptor plane = {3, offsets[i] == offset ? address : 0x11000000, 2 * PITCH * HEIGHT,
                                               2 * PITCH, 2 * WIDTH, HEIGHT};
        memcpy(context + offsets[i], &plane, sizeof plane);
    }
}

/* Stock's step for one header: the Exif record holds the plane's size, then the hook runs. True when the size changed. */
static bool header(unsigned char kind, unsigned int address)
{
    const unsigned char kinds[2] = {0x4c, kind};
    const unsigned int before = stamps;
    size()[0] = WIDTH;
    size()[1] = HEIGHT;
    if (address)
        planes_at(CONTEXT_PLANE, address);
    FM_PictureShape_scaledHeader((uintptr_t)context, (uintptr_t)tags, kinds);
    assert(stamps == before + 1);
    return size()[0] != WIDTH || size()[1] != HEIGHT;
}

/* The small planes of every kind of file, each at an address of its own above `address`. */
enum { MEGABYTE = 0x100000, OWN = 1, SMALL_SHOT = 3, FIRST = 5 };
static unsigned char record[CONTEXTS][0x200] __attribute__((aligned(8)));
static void small_planes_at(unsigned int address)
{
    unsigned char *const first = record[(context - contexts[0]) / sizeof *contexts];
    const uintptr_t at = (uintptr_t)first;
    unsigned char *const places[] = {context + CONTEXT_PREVIEW, context + CONTEXT_THUMBNAIL, context + CONTEXT_SMALL_PREVIEW,
                                     context + CONTEXT_SMALL_THUMBNAIL, first + FIRST_PREVIEW, first + FIRST_THUMBNAIL};
    for (unsigned int i = 0; i < 6; ++i) {
        const struct plane_descriptor plane = {.address = address + (i + 1) * MEGABYTE};
        memcpy(places[i], &plane, sizeof plane);
    }
    memcpy(context + CONTEXT_FIRST_RECORD, &at, sizeof at);
}

/* Stock's encode of a small plane: true when a shot's border would be drawn in it. */
static bool small(unsigned int address, bool thumbnail)
{
    const unsigned int width = thumbnail ? 160 : 640, height = thumbnail ? 120 : 480, before = FM_PictureShape_scaledSmallMissed;
    /* No pixels: small pictures are looked for here, not drawn, so a found one counts as missed. */
    small_reached(&(struct FM_StillSmallReached){.plane = {address, 2 * width, {0, 0, width, height}}});
    return FM_PictureShape_scaledSmallMissed != before;
}

/* A file's two, of one of the three kinds above; and not the one for the other. */
static bool both_small(unsigned int address, unsigned int kind)
{
    const unsigned int preview = address + kind * MEGABYTE, thumbnail = preview + MEGABYTE;
    const bool found = small(thumbnail, true);
    assert(small(preview, false) == found && !small(preview, true) && !small(thumbnail, false));
    return found;
}

/* Stock's step for one picture: true when the border's pass takes it and the encoder then reads the header's window. */
static bool picture(unsigned int address)
{
    const FM_StillSource source = {.encode = contexts, .plane = {address, 2 * PITCH, {0, 0, WIDTH, HEIGHT}}};
    const FM_StillShot still = {.source = &source};
    const Picture *taken = FM_PictureShape_scaledShot(&still);
    if (!taken)
        return false;
    Run run = {.picture = taken};
    cleanup(NULL, &run, FM_STILL_COMPLETED);
    assert(encoded.width == taken->shot.layout.window.width && encoded.height == taken->shot.layout.window.height);
    return true;
}

#include "canvas_exits.h"

int main(void)
{
    const unsigned char jpegs[] = {ORDINARY, FINISHED}, others[] = {RAF, 3, TIFF, TIFF_PREVIEW};
    const unsigned int planes[] = {PLANE, FINISHED_PLANE};
    FM_PictureShape_setBorder(asked);
    small_planes_at(SMALL);
    for (unsigned int k = 0; k < 2; ++k)
        for (unsigned int p = 0; p < 2; ++p) {
            border = (struct FM_PictureBorder){0};
            assert(!header(jpegs[k], planes[p]) && !both_small(SMALL, OWN) && !picture(planes[p]));
            border.percent = 5;
            assert(header(jpegs[k], planes[p]) && size()[0] == 5968 && size()[1] == 4160);
            assert(both_small(SMALL, OWN));
            /* Only that shot's plane, and only once. */
            assert(!picture(planes[!p]) && picture(planes[p]) && !picture(planes[p]) && !both_small(SMALL, OWN));
        }
    /* In the photo's own proportions the file keeps its size, and the shot is taken all the same. */
    for (unsigned int k = 0; k < 2; ++k) {
        border = (struct FM_PictureBorder){.percent = 5, .ratio = FM_PICTURE_BORDER_AS_PHOTO, .luma = 255};
        const unsigned int before = FM_PictureShape_scaledHeaders;
        assert(!header(jpegs[k], planes[k]) && FM_PictureShape_scaledHeaders == before + 1);
        assert(size()[0] == WIDTH && size()[1] == HEIGHT);
        assert(both_small(SMALL, OWN) && picture(planes[k]) && !picture(planes[k]) && !both_small(SMALL, OWN));
    }
    border = (struct FM_PictureBorder){.percent = 5};
    /* A RAF's header, before the JPEG's or between it and its picture, changes nothing in the file and drops no border:
     * it names the same plane. The JPEG's small pictures keep their border, the RAF's own, in other planes, stay stock. */
    for (unsigned int k = 0; k < sizeof others; ++k) {
        assert(!header(others[k], PLANE) && !both_small(SMALL, OWN) && !picture(PLANE));
        for (unsigned int j = 0; j < 2; ++j) {
            assert(header(jpegs[j], PLANE) && !header(others[k], PLANE) && both_small(SMALL, OWN));
            assert(!small(SMALL + 9 * MEGABYTE, true));
            assert(picture(PLANE));
        }
    }
    /* The shots that make two pictures, and the one whose picture has a plane of its own. */
    const struct { unsigned int type, flags, small, kind, offset, small_planes; } shots[] = {
        {0x19, 0, 0, ORDINARY, CONTEXT_FIRST_PLANE, FIRST}, {0x19, 0, 1, FINISHED, CONTEXT_PLANE, OWN},
        {0x1a, 0, 0, ORDINARY, CONTEXT_FIRST_PLANE, FIRST}, {0x21, 0x400, 0, ORDINARY, CONTEXT_FIRST_PLANE, FIRST},
        {0x21, 0x400, 0, FINISHED, CONTEXT_PLANE, OWN},     {0x21, 0, 1, FINISHED, CONTEXT_SMALL_PLANE, SMALL_SHOT},
        {0x21, 0, 1, ORDINARY, CONTEXT_PLANE, OWN},         {0x21, 0, 0, FINISHED, CONTEXT_PLANE, OWN},
    };
    for (unsigned int k = 0; k < sizeof shots / sizeof *shots; ++k) {
        memset(context, 0, sizeof *contexts);
        context[CONTEXT_SHOT_TYPE] = (unsigned char)shots[k].type;
        context[CONTEXT_SMALL_SHOT] = (unsigned char)shots[k].small;
        memcpy(context + CONTEXT_SHOT_FLAGS, &shots[k].flags, 4);
        planes_at(shots[k].offset, PLANE);
        small_planes_at(SMALL);
        assert(header((unsigned char)shots[k].kind, 0));
        for (unsigned int kind = OWN; kind <= FIRST; kind += 2)
            assert(both_small(SMALL, kind) == (kind == shots[k].small_planes));
        assert(picture(PLANE));
    }
    memset(context, 0, sizeof *contexts);
    /* A plane the still passes refuse: the file says its true size, and no picture is taken. */
    refused = true;
    for (unsigned int k = 0; k < 2; ++k)
        assert(!header(jpegs[k], PLANE) && !both_small(SMALL, OWN) && FM_PictureShape_scaledRefused == k + 1 && !picture(PLANE));
    refused = false;
    /* No plane. */
    planes_at(CONTEXT_PLANE, 0);
    assert(!header(ORDINARY, 0) && !header(FINISHED, 0) && !FM_PictureShape_scaledMissed);

    /* Photos in work side by side: every one keeps its own small pictures, whatever headers come in between. */
    for (unsigned int round = 0; round < 200; ++round) {
        unsigned int waiting_photos = 0, seen = round * 2654435761u;
        bool in_work[CONTEXTS] = {false};
        for (unsigned int step = 0; step < 60; ++step) {
            const unsigned int n = (seen = seen * 1103515245u + 12345u) >> 16, k = n % CONTEXTS;
            const unsigned int plane = 0x50000000 + k * 64 * MEGABYTE, small_plane = SMALL + k * 16 * MEGABYTE;
            context = contexts[k];
            small_planes_at(small_plane);
            if (in_work[k]) {
                if (n / CONTEXTS % 3 == 0) {
                    assert(picture(plane) && !picture(plane));
                    in_work[k] = false;
                    --waiting_photos;
                }
            } else {
                const unsigned int full = FM_PictureShape_scaledFull;
                in_work[k] = header(jpegs[n / CONTEXTS % 2], plane);
                /* A fifth one stays stock and says its true size; the four are not touched. */
                assert(in_work[k] == (waiting_photos < WAITING) && FM_PictureShape_scaledFull == full + !in_work[k]);
                assert(in_work[k] || (size()[0] == WIDTH && size()[1] == HEIGHT && !picture(plane)));
                waiting_photos += in_work[k];
            }
            context = contexts[n % 7 % CONTEXTS];
            planes_at(CONTEXT_PLANE, 0x50000000 + n % 7 % CONTEXTS * 64 * MEGABYTE);
            assert(!header(RAF, 0));
            for (unsigned int i = 0; i < CONTEXTS; ++i)
                assert(both_small(SMALL + i * 16 * MEGABYTE, OWN) == in_work[i]);
        }
        for (unsigned int i = 0; i < CONTEXTS; ++i)
            assert(picture(0x50000000 + i * 64 * MEGABYTE) == in_work[i]);
    }
    /* A photo whose picture never came gives its place back when its context gets another photo, with a border or without. */
    context = contexts[0];
    for (unsigned int k = 0; k < 3 * WAITING; ++k)
        assert(header(ORDINARY, PLANE + k * MEGABYTE) && header(FINISHED, FINISHED_PLANE + k * MEGABYTE));
    border.percent = 0;
    assert(!header(ORDINARY, 0x11100000) && !picture(PLANE + (3 * WAITING - 1) * MEGABYTE));
    assert(picture(FINISHED_PLANE + (3 * WAITING - 1) * MEGABYTE) && !FM_PictureShape_scaledMissed);
    canvas_exits();
    puts("ok");
    return 0;
}
