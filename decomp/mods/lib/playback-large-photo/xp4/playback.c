/* Playback of JPEGs larger than the camera's own 6240x4160, on the X-T4 2.12, up to the size that was asked for.
 *
 * Stock refuses such a file in its size check (0x0411ab88) and shows the 160x120 thumbnail. The check is there for a reason: the
 * picture is decoded to 0x0caaf000, into memory for one of 6240x4160, and the JPEG that is being read lies right behind it.
 *
 * At full size the picture may go over the JPEG's place, because the JPEG is read to another one: 0x21ec5000, where stock reads
 * the JPEGs of the photos before and after. Playback has one request at a time, and the neighbors' are done or not begun when the
 * photo on the screen is read, so that buffer is idle then. Decoder and JPEG never share a byte:
 *      0x0caaf000 + 66,048,000 (6880x4800) = 0x109ac000, and four black rows; playback's next buffer begins at 0x10f3b000.
 * What does not fit that, or finds the memory in use, is decoded at half size, which the JPEG decoder can do by itself, into
 * stock's own bounds. Stock's check is then asked about the half size.
 *   1. FM_PlaybackLargePhoto_check, in front of the check. For the picture playback is about to show, and nobody else, it lets the size
 *      pass or puts half of it into what stock has read from the file. All of playback works from there: the decoded picture's
 *      pitch and rows, the reduction to the screen, the zoom. For the full size it also has the file read again from its first
 *      byte, to the other place; of the JPEG only the head has been read by then.
 *   2. FM_PlaybackLargePhoto_job, where the decoder's job is filled in. A main picture whose own header says it is that large gets the
 *      decoder's half scale, or keeps the full one if step 1 has moved the JPEG and it is there whole. This looks at the JPEG
 *      itself: any other full decode of such a file must not start, whoever asks.
 * And FM_PlaybackLargePhoto_describe has the file's own size printed with the photo.
 *
 * FM_PlaybackLargePhoto_own is about every file with a border, also a smaller one: the camera's own files are those of its name and of a
 * size in its list (0x043163c8). Others get no RAW CONVERSION, although the RAF beside the JPEG is as it always is. The files with a
 * border get that one back, and nothing else: stock's RESIZE never returns from its resize engine for some of their shapes.
 * hooks.c brings the four in place of stock's functions. Until a size is asked for all four are stock's. */
#include "../include/fm_playback_large_photo.h"
#include "playback.h"
#include <stdbool.h>
#include <stdint.h>

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

enum {
    STOCK_WIDTH = 6240, STOCK_HEIGHT = 4160, STOCK_BYTES = 2 * STOCK_WIDTH * STOCK_HEIGHT,
    MOST_WIDTH = 7200, MOST_HEIGHT = 4800,              /* the largest whose memory was counted out here */
    PICTURE = 0x0CAAF000,                               /* where playback decodes to; up to 0x0fc3f000, STOCK_BYTES and a little */
    NEIGHBOR = 0x1BD43000,                              /* the same for the photos before and after it; up to 0x21ec5000 */
    HEAD = 0x29000,                                     /* as much of a file as stock's own reader of the header looks at */
    PICTURE_END = 0x10F3B000,                           /* behind the picture and the JPEG's usual place; another buffer from here */
    JPEG = 0x0FC3F000, JPEG_ELSEWHERE = 0x21EC5000, JPEG_ROOM = 0x012FC000,     /* the second is the neighbors', of the same size */
    COPY = 0x2A8C4000,                            /* stock copies the picture to 0x246c5000 (touch zoom) and to here */
    BLACK_ROWS = 4,                                     /* stock draws them below every picture (0x0412c024) */
    REDUCED_ROOM = 0x0040B000,                          /* 0x0c6a4000 up to PICTURE: between the two steps of a large reduction */
    FULL = 0, HALF = 1, EIGHTH = 3,                               /* the decoder's scale: 0 to 3 for 1/1, 1/2, 1/4, 1/8 (0xfffa10a0) */
    YCC_422 = 2,
};

/* Stock's memory. The check has three callers; this is behind the call that decides about the picture on the screen. */
#define FROM_PLAYBACK 0x04128EF4u
#define REQUEST_PHOTO 0x0392D8DCu       /* the request in work: whose picture it is */
#define REQUEST_OUT 0x0392D8F8u         /* and where it is decoded to */
#define REQUEST_JPEG 0x0392D8F0u        /* where its file is read to */
#define REQUEST_READS 0x0392D918u       /* 1: it reads the file, not only what is there already */
#define REQUEST_MAIN 0x0392D919u        /* 1 for the file's main picture, 0 for a quick look at its preview */
#define REQUEST_SOURCE 0x0392D91Au      /* and 0 with it */
#define REQUEST_FILE 0x0392D938u        /* the file's record: +0x88 bytes, +0x8c their upper half */
#define REQUEST_READ 0x0392DD8Cu        /* points to how many bytes have been read: to the first of these two when playback keeps */
#define READ_KEPT 0x0392DD84u           /* the number, for a next request for the same photo; it reads only what is missing */
#define REQUEST_IS_READ 0x0392DDC5u     /* 1: nothing more will be read */
#define MEMORY_IS_PLAYBACKS 0x03926423u /* 1: nothing of a photo is in work any more. Until then stock reads no neighbor to its buffer */
#define BUSY_COUNT 0x03735B34u          /* the memory pools' list of what is taken: entries of 0x24 bytes, +8 bank, +0xc address, */
#define BUSY_LIST 0x037311D8u           /* +0x10 bytes */
#define READER_KIND 0x0390716Du         /* 2: the size is not the JPEG's own yet */
#define JOB 0x0394347Cu                 /* the decoder's job: +0x20 end, +0x24 result, +0x28 and +0x2c details, +0x30 scale */
#define JOB_TIMEOUT 0x039434C9u         /* 2: its 3 seconds were over */
#define JOB_LEFT 0x039434D0u            /* 1: stopped before it ended */
#define JOB_FILLED 0x04110B9Cu
#define LONG_BRANCH 0xE51FF004u

#ifdef FM_PLAYBACK_LARGE_PHOTO_HOST_TEST
uint8_t *play_memory(uint32_t address);
uint32_t stock_check(uint8_t *info);
void stock_fill(const uint8_t *job);
void stock_describe(const uint8_t *photo);
uint32_t stock_own(uint32_t width, uint32_t height);
void let_convert(bool yes);
void show_first(uint32_t size);
void show_second(uint32_t size);
#define AT(type, address) (*(volatile type *)play_memory(address))
#define BYTES(address) ((const uint8_t *)play_memory(address))
#else
#define AT(type, address) (*(volatile type *)(address))
#define BYTES(address) ((const uint8_t *)(address))
#define stock_check FM_PlaybackLargePhoto_stock_check
#define stock_fill FM_PlaybackLargePhoto_stock_job
#define stock_describe FM_PlaybackLargePhoto_stock_describe
#define stock_own FM_PlaybackLargePhoto_stock_own
#define let_convert(yes) ((void)(FM_PlaybackLargePhoto_converts = (yes)))
#define show_first ((void (*)(uint32_t))0x0410A0B0u)            /* the size printed, height and width; the other way round */
#define show_second ((void (*)(uint32_t))0x0410A11Cu)           /* for a photo turned by a quarter */
#endif

volatile uint8_t FM_PlaybackLargePhoto_converts;

enum why { FINE, WHY_SIZE, WHY_SAMPLING, WHY_BOUND, WHY_KIND, WHY_PLACE, WHY_HOOK, WHY_FAILED, WHY_STOCK };

/* For a debugger, in words, since power-on. */
volatile struct FM_PlaybackLargePhoto_state {
    uint32_t accepted;                  /*  0: checks passed with half the size */
    uint32_t refused, why;              /*  1,  2: too large and left to stock's thumbnail; the last reason (enum why) */
    uint32_t half;                      /*  3: decodes started at half size */
    uint32_t done, left, failed;        /*  4,  5,  6: how they ended; `left` when playback stopped them. After one failure all are refused */
    uint32_t width, height;             /*  7,  8: the last large file */
    uint32_t pitch, rows;               /*  9, 10: its decoded picture, in pixels */
    uint32_t result, error, count, end; /* 11 to 14: stock's record of the last one that ended: 0 fine, 1 and 2 errors,
                                         *           0x20 out of time (it is stopped then); then its +0x28, +0x2c and +0x20 */
    uint32_t odd;                       /* 15: large pictures that came without a passed check; decoded at 1/8, the smallest there is */
    uint32_t running;                   /* 16: 1 from a half-size start until the next picture's check or job, 2 for a full one */
    uint32_t full, full_done;           /* 17, 18: decodes started at full size, and those that ended well */
    uint32_t full_left, full_failed;    /* 19, 20: stopped by playback; failed: after one, half size */
    uint32_t not_full, not_full_why;    /* 21, 22: main pictures that went to half size, and the last reason (enum half_why) */
    uint32_t jpeg_bytes;                /* 23: the file of the last full decode */
} FM_PlaybackLargePhoto_state __attribute__((used));
#define state FM_PlaybackLargePhoto_state
enum half_why { NOT_HALF, HALF_BOUND, HALF_REDUCTION, HALF_FILE, HALF_REQUEST, HALF_BUSY, HALF_FAILED };

struct picture { uint32_t width, height, pitch, rows; };

static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }
static uint32_t most_width(void) { return least(FM_PlaybackLargePhoto_asked.width, MOST_WIDTH); }
static uint32_t most_height(void) { return least(FM_PlaybackLargePhoto_asked.height, MOST_HEIGHT); }
static bool asked(void) { return most_width() && most_height(); }

static bool large(uint32_t width, uint32_t height)
{
    return width > STOCK_WIDTH || height > STOCK_HEIGHT;
}

/* The half-size picture of a large file, or why there is none. The decoder works in blocks of 16x8 pixels at 4:2:2, 8x4 of them at
 * half scale, and puts its rows out without a gap (seen on the camera: 3432 pixels a row for a file of 6864). Playback counts rows
 * of a multiple of 16 pixels, so the two agree for a width that is a multiple of 32 only; lib/matte/inset gives its files one. */
static enum why half_of(uint32_t width, uint32_t height, struct picture *half)
{
    if (width > most_width() || height > most_height() || width < STOCK_WIDTH / 2 || height < STOCK_HEIGHT / 2 || (width & 31) ||
        (height & 7))
        return WHY_SIZE;
    half->width = width / 2;
    half->height = height / 2;
    half->pitch = half->width;
    half->rows = (half->height + 7) & ~7u;
    return 2 * half->pitch * half->rows <= STOCK_BYTES ? FINE : WHY_BOUND;
}

/* The size in the JPEG's own frame header. False when it is not within the first `bytes`. */
static bool frame_of(const uint8_t *jpeg, uint32_t bytes, uint32_t *width, uint32_t *height, bool *ycc422)
{
    uint32_t at = 2;
    if (bytes < 4 || jpeg[0] != 0xFF || jpeg[1] != 0xD8)
        return false;
    for (unsigned int segments = 0; segments < 64; ++segments) {
        if (at + 4 > bytes || jpeg[at] != 0xFF)
            return false;
        const uint32_t marker = jpeg[at + 1], length = (uint32_t)jpeg[at + 2] << 8 | jpeg[at + 3];
        if (marker >= 0xC0 && marker <= 0xC2) {
            const uint8_t *frame = jpeg + at + 4;
            if (length < 17 || at + 19 > bytes)
                return false;
            *height = (uint32_t)frame[1] << 8 | frame[2];
            *width = (uint32_t)frame[3] << 8 | frame[4];
            *ycc422 = marker == 0xC0 && frame[0] == 8 && frame[5] == 3 && frame[7] == 0x21 && frame[10] == 0x11 && frame[13] == 0x11;
            return true;
        }
        if (marker < 0xC0 || (marker >= 0xD0 && marker <= 0xDA) || marker == 0xFF || length < 2)
            return false;
        at += 2 + length;
    }
    return false;
}

/* What became of the last decode. The job's record stays until the next one is filled in. */
static void settle(void)
{
    if (!state.running)
        return;
    const bool full = state.running == 2;
    state.running = 0;
    state.result = AT(uint8_t, JOB_TIMEOUT) == 2 ? 0x20 : AT(uint8_t, JOB + 0x24);
    state.end = AT(uint32_t, JOB + 0x20);
    state.error = AT(uint32_t, JOB + 0x28);
    state.count = AT(uint32_t, JOB + 0x2C);
    if (state.result != 0x20 && (AT(uint8_t, JOB_LEFT) || !(state.result || state.end)))
        ++*(full ? &state.full_left : &state.left);
    else if (state.result)
        ++*(full ? &state.full_failed : &state.failed);
    else
        ++*(full ? &state.full_done : &state.done);
}

/* Playback's three records of a photo: the one on the screen, and its neighbors when they become it. Every other user of the same
 * loader (index views, crop, resize, the phone's 3 MB pictures, prints) has a record of its own. */
#define SCREEN 0x03929094u
static bool on_the_screen(uint32_t photo)
{
    return photo == SCREEN || photo == 0x0392A724 || photo == 0x0392BDB4;
}

static struct { uint32_t width, height, half_width, half_height; } screen;      /* the file on the screen while it is decoded at half size */
static bool promised;                   /* playback's last check passed with half the size; its job is the next one */
static uint32_t moved;                  /* it passed with the full one: the bytes of the file that is read to JPEG_ELSEWHERE */

enum { PHOTO_OWN = 0x36D, PHOTO_SIZE = 0x371, PHOTO_SHAPE = 0x372 };           /* bytes of a photo's data for the screens */
enum { INFO_WIDTH = 0x2C, INFO_HEIGHT = 0x30, INFO_SAMPLING = 0x47, INFO_WIDE = 0x904 };

static uint32_t word(const uint8_t *at)
{
    uint32_t value;
    __builtin_memcpy(&value, at, sizeof value);
    return value;
}

/* Stock makes the picture smaller by at most 8 in one step, and takes two for more, with 2x the result in between (0x041110f0).
 * That has REDUCED_ROOM, which ends where the picture begins. Only the whole screen, 900x600, can be too much for it. */
static bool reduction_fits(uint32_t width, uint32_t height)
{
    uint32_t across = 900, down = 900 * height / width;
    if (down > 600)
        down = 600, across = 600 * width / height;
    if ((width - 1) * 4096 / (across - 1) <= 0x8000 && (height - 1) * 4096 / (down - 1) <= 0x8000)
        return true;
    return 2 * ((2 * across + 3) & ~3u) * (2 * down) <= REDUCED_ROOM;
}

/* Is anything of a photo still in work, or a canvas, where the JPEG goes or where stock copies the shown picture to? Stock itself
 * does not ask; a picture larger than its own reaches further. */
static bool memory_busy(uint32_t bytes)
{
    /* A photo that is still to be finished may get its memory at any time, so the list alone does not say enough. */
    if (AT(uint8_t, MEMORY_IS_PLAYBACKS) != 1)
        return true;
    const uint32_t entries = AT(uint32_t, BUSY_COUNT);
    if (entries > 0x200)
        return true;
    for (uint32_t k = 0; k < entries; ++k) {
        const uint32_t entry = BUSY_LIST + 0x24 * k, address = AT(uint32_t, entry + 0xC), size = AT(uint32_t, entry + 0x10);
        if (!(AT(uint32_t, entry + 8) & 0xFF) && address < COPY + bytes && (address >= JPEG_ELSEWHERE || size > JPEG_ELSEWHERE - address))
            return true;
    }
    return false;
}

/* Why the main picture cannot be decoded at full size. The size has passed half_of. */
static enum half_why not_full(uint32_t width, uint32_t height)
{
    const uint32_t bytes = 2 * width * height, count = AT(uint32_t, REQUEST_READ);
    if (state.full_failed)
        return HALF_FAILED;
    if (bytes + 2 * width * BLACK_ROWS > PICTURE_END - PICTURE)
        return HALF_BOUND;
    if (!reduction_fits(width, height))
        return HALF_REDUCTION;
    if (AT(uint32_t, REQUEST_PHOTO) != SCREEN || AT(uint32_t, REQUEST_JPEG) != JPEG || AT(uint8_t, REQUEST_READS) != 1 ||
        AT(uint8_t, REQUEST_IS_READ) || count != READ_KEPT)
        return HALF_REQUEST;
    const uint32_t file = AT(uint32_t, REQUEST_FILE);
    if (!file || AT(uint32_t, file + 0x8C) || !AT(uint32_t, file + 0x88) || AT(uint32_t, file + 0x88) > JPEG_ROOM)
        return HALF_FILE;                       /* a longer one is read in pieces */
    return memory_busy(bytes) ? HALF_BUSY : NOT_HALF;
}

/* In place of 0x0411ab88(info), which says 0 when playback can decode the file. */
uint32_t FM_PlaybackLargePhoto_check(uint8_t *info, uint32_t caller)
{
    struct picture half;
    const uint32_t photo = AT(uint32_t, REQUEST_PHOTO), out = AT(uint32_t, REQUEST_OUT);
    if (caller != FROM_PLAYBACK || !asked())
        return stock_check(info);
    promised = false;                   /* also of a photo whose decode never came, when somebody else asks next */
    moved = 0;
    if (!on_the_screen(photo))
        return stock_check(info);
    settle();
    if (photo == SCREEN)
        screen.width = 0;
    const uint32_t width = word(info + INFO_WIDTH), height = word(info + INFO_HEIGHT);
    if (!large(width, height) || (word(info + INFO_WIDE) & 0x60))       /* panoramas have limits of their own */
        return stock_check(info);
    enum why why = half_of(width, height, &half);
    if (why == FINE && info[INFO_SAMPLING] != YCC_422)
        why = WHY_SAMPLING;
    if (why == FINE && AT(uint8_t, READER_KIND) == 2)
        why = WHY_KIND;
    if (why == FINE && out != (photo == SCREEN ? PICTURE : NEIGHBOR))
        why = WHY_PLACE;
    if (why == FINE && AT(uint32_t, JOB_FILLED) != LONG_BRANCH)
        why = WHY_HOOK;
    if (why == FINE && state.failed)
        why = WHY_FAILED;
    if (why == FINE) {
        __builtin_memcpy(info + INFO_WIDTH, &half.width, 4);
        __builtin_memcpy(info + INFO_HEIGHT, &half.height, 4);
        const uint32_t answer = stock_check(info);
        if (!answer) {
            state.width = width;
            state.height = height;
            state.pitch = half.pitch;
            state.rows = half.rows;
            ++state.accepted;
            promised = true;
            if (photo == SCREEN)
                screen.width = width, screen.height = height, screen.half_width = half.width, screen.half_height = half.height;
            /* The quick look decodes the file's preview and stays with half the size. */
            if (AT(uint8_t, REQUEST_MAIN) != 1 || AT(uint8_t, REQUEST_SOURCE))
                return 0;
            const enum half_why reason = not_full(width, height);
            if (reason) {
                ++state.not_full;
                state.not_full_why = reason;
                return 0;
            }
            promised = false;
            moved = AT(uint32_t, AT(uint32_t, REQUEST_FILE) + 0x88);
            AT(uint32_t, REQUEST_JPEG) = JPEG_ELSEWHERE;
            AT(uint32_t, READ_KEPT) = 0;
            state.pitch = width;
            state.rows = height;
            __builtin_memcpy(info + INFO_WIDTH, &width, 4);
            __builtin_memcpy(info + INFO_HEIGHT, &height, 4);
            return 0;
        }
        __builtin_memcpy(info + INFO_WIDTH, &width, 4);
        __builtin_memcpy(info + INFO_HEIGHT, &height, 4);
        why = WHY_STOCK;
    }
    ++state.refused;
    state.why = why;
    return stock_check(info);
}

/* A job as playback hands it over. */
struct job {
    uint8_t part, unused, refill, ycc420;       /* part 0: the file's main picture; others are its previews */
    uint16_t width, height;
    uint32_t jpeg, bytes, out;
};

/* In place of 0x04110b9c(job), which fills in the decoder's job; it is started later, by the same task. The job's size is that of
 * the picture that comes out, so the limit stock gives the decoder (0xfffa1104) is exactly that picture's bytes. */
void FM_PlaybackLargePhoto_job(const uint8_t *handed)
{
    struct job job;
    struct picture half;
    uint32_t width = 0, height = 0;
    bool ycc422 = false;
    if (!asked()) {
        stock_fill(handed);
        return;
    }
    __builtin_memcpy(&job, handed, sizeof job);
    const uint8_t *const jpeg = BYTES(job.jpeg);
    /* A file of more than 19 MB is read in pieces, and each further one comes here, too, while the decoder waits for it. It keeps
     * the scale it started with. */
    if (state.running && !job.part && (job.bytes < 2 || jpeg[0] != 0xFF || jpeg[1] != 0xD8)) {
        stock_fill(handed);
        return;
    }
    settle();
    stock_fill(handed);
    if (job.part)
        return;
    const uint32_t whole = moved, kept = AT(uint32_t, READ_KEPT);
    moved = 0;
    /* The file is not at its usual place, and the picture goes over its head there: the next request has to read all of it. */
    if (whole)
        AT(uint32_t, READ_KEPT) = 0;
    const bool ours = promised && job.width == state.pitch && job.height == state.rows && (job.out == PICTURE || job.out == NEIGHBOR);
    promised = false;
    if (frame_of(jpeg, job.bytes < HEAD ? job.bytes : HEAD, &width, &height, &ycc422)) {
        if (whole && job.jpeg == JPEG_ELSEWHERE && job.bytes == whole && kept == whole && job.out == PICTURE && !job.refill &&
            ycc422 && !job.ycc420 && job.width == width && job.height == height) {
            AT(uint8_t, JOB + 0x30) = FULL;
            AT(uint32_t, JOB + 0x20) = 0;
            state.jpeg_bytes = whole;
            ++state.full;
            state.running = 2;
            return;
        }
        /* Stock's own panoramas are wider, up to 9600x2160, and fit as they are. */
        if (!large(width, height) || (!whole && job.width >= width && job.height >= height && 2u * job.width * job.height <= STOCK_BYTES))
            return;
        if (whole)
            goto odd;
        if (half_of(width, height, &half) != FINE || !ycc422 || job.ycc420 || job.width != half.pitch || job.height != half.rows)
            goto odd;
    } else if (whole) {
        goto odd;
    } else if (!ours) {
        return;                         /* no header to read, and nobody was told half a size: stock's own case */
    }
    if (job.out == PICTURE || job.out == NEIGHBOR) {
        AT(uint8_t, JOB + 0x30) = HALF;
        AT(uint32_t, JOB + 0x20) = 0;
        ++state.half;
        state.running = 1;
        return;
    }
odd:
    AT(uint8_t, JOB + 0x30) = EIGHTH;
    ++state.odd;
}

/* The sizes a file with a border has: the encoder's steps, from a small photo's on. 4000x3000 is on the camera's own list of exceptions. */
static bool bordered(uint32_t width, uint32_t height)
{
    return !(width & 15) && !(height & 7) && width >= 1040 && height >= 720 && width <= most_width() && height <= most_height() &&
           !(width == 4000 && height == 3000);
}

/* In place of 0x0410dc70(width, height), which looks the size up in stock's list. Stock asks it of a file with the camera's name. */
uint32_t FM_PlaybackLargePhoto_own(uint32_t width, uint32_t height)
{
    return stock_own(width, height) || bordered(width & 0xFFFF, height & 0xFFFF);
}

/* A file with a border and with the camera's name. RAW CONVERSION starts at the IMAGE SIZE of the photo it is opened from, and stock's
 * list has none for this one: 13, and -1 for the shape. The photo gets the size it was taken at, or nearly: a border around M or S
 * is at most a tenth of the photo's. */
static bool converts(uint8_t *photo, uint32_t width, uint32_t height)
{
    if (!photo[PHOTO_OWN] || stock_own(width, height) || !bordered(width, height))
        return false;
    photo[PHOTO_SIZE] = width > 4992 || height > 3400 ? 10 : width > 3500 || height > 2400 ? 9 : 7;     /* L, M, S */
    photo[PHOTO_SHAPE] = 0;                                                                             /* 3:2 */
    return true;
}

/* In place of 0x0411ba60(photo), which hands a photo's data to the screens that print it. For the photo on the screen the size is
 * said again as the file has it; what is printed is all these two set. */
void FM_PlaybackLargePhoto_describe(uint8_t *photo)
{
    const bool halved = screen.width && photo == BYTES(SCREEN + 0x1C) && word(photo) == screen.half_width && word(photo + 4) == screen.half_height;
    const bool lets = converts(photo, halved ? screen.width : word(photo), halved ? screen.height : word(photo + 4));
    let_convert(lets);                  /* before the screens hear of the photo */
    if (lets)
        photo[PHOTO_OWN] = 0;           /* for the screens it is not the camera's own, as in stock */
    stock_describe(photo);
    if (lets)
        photo[PHOTO_OWN] = 1;           /* the next time it is described */
    if (!halved)
        return;
    const bool turned = photo[0x364] & 1;
    show_first(turned ? screen.width : screen.height);
    show_second(turned ? screen.height : screen.width);
}
