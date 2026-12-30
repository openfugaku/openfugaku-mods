/* leased/small.h on the host: which thumbnail takes the look, the picture rectangle and the average. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include "fm_caches.h"
#include "../include/fm_still_queries.h"

#define XPP_CAPTURE_KIND_OFFSET 0x418
#define XPP_STILL_RESIZE_TICKETS 1u
static volatile unsigned int xpp_still_plane_order = 0x03020100u;
static int mapped;
static int xpp_still_mapped_rw(unsigned int a, unsigned int n) { (void)a; (void)n; return mapped; }
int (FM_Caches_transfer)(const void *p, unsigned int n, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    (void)kind; (void)flags;
    assert(!((uintptr_t)p & 63u) && !(n & 63u));
    return 0;
}

struct plane_descriptor { unsigned int format, source, bytes, pitch_bytes, width_bytes, height, flags; };
enum { SHOT_FRAME = 0x2c, SHOT_PRIMARY = 0x70, SHOT_PREVIEW = 0xe0, SHOT_THUMBNAIL = 0x118, NORMAL_CAPTURE = 0x21, RAW_ONLY = 1 };
enum { IDLE, PROCESSING, READY, PHASE_MASK = 7 };
struct resize_ticket { const unsigned char *shot; unsigned int frame, state; };
static struct resize_ticket owner[1];
static unsigned int ticket_state(const struct resize_ticket *t) { return t->state; }
static int same_shot(const struct resize_ticket *t, const unsigned char *s, unsigned int f) { return t->shot == s && t->frame == f; }
static unsigned char input_ccd_raw[1];
static int normal_capture(const unsigned char *s) { return s[XPP_CAPTURE_KIND_OFFSET] - NORMAL_CAPTURE < 4u; }
#include "../leased/small.h"

static int cropped;
bool FM_XppStillSavedWindow(uint32_t x, uint32_t y, uint32_t w, uint32_t h, FM_StillRect *out)
{
    (void)x; (void)y;
    *out = (FM_StillRect){w / 4, 0, w / 2, h};
    return cropped;
}

static _Alignas(4) unsigned char shot[0x500], request[0x100];

static struct plane_descriptor *plane(unsigned int at) { return (void *)(shot + at); }

static const unsigned int *prepare(const struct plane_descriptor *picture)
{
    const unsigned char *named = 0;
    remember_preview(shot, picture);
    const unsigned int *channel = FM_XppStill_smallPrepare(request, &named);
    assert(!channel || named == shot);
    return channel;
}

int main(void)
{
    /* The descriptors hold 32-bit addresses. */
    unsigned char *memory = mmap((void *)0x20000000, 0x40000, PROT_READ | PROT_WRITE,
                                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    assert(memory == (void *)0x20000000);
    unsigned int preview = 0x20000000, thumb = 0x20030000;
    *plane(SHOT_PRIMARY) = (struct plane_descriptor){1, 0x80000000u, 48000000, 12000, 12000, 4000, 0};
    *plane(SHOT_PREVIEW) = (struct plane_descriptor){0, preview, 153600, 640, 640, 240, 0};
    *plane(SHOT_THUMBNAIL) = (struct plane_descriptor){0, thumb, 38400, 320, 320, 120, 0};
    shot[SHOT_FRAME] = 7;
    shot[XPP_CAPTURE_KIND_OFFSET] = NORMAL_CAPTURE;
    unsigned int *channel = (void *)(request + 0xa0);
    channel[3] = 160;
    channel[5] = thumb;
    const struct plane_descriptor picture = {0, preview + 13 * 640, 0, 640, 640, 213, 0};

    assert(!prepare(&picture));                 /* no thumbnail encode in progress */
    small_shot = shot;
    const unsigned int *got = prepare(&picture);
    assert(got && got[0] == 320 && got[3] == 320 && got[4] == 213 && !got[1] && got[2] == 13 && got[5] == preview);
    const unsigned char *named;
    assert(!FM_XppStill_smallPrepare(request, &named));     /* a record serves one encode */

    channel[5] = thumb + 0x1000;                /* the RAF's thumbnail, another plane */
    assert(!prepare(&picture));
    channel[5] = thumb;
    owner[0] = (struct resize_ticket){shot, 7, READY};      /* already derived from the finished photo */
    assert(!prepare(&picture));
    owner[0].state = IDLE;
    input_ccd_raw[0] = RAW_ONLY;
    assert(!prepare(&picture));
    input_ccd_raw[0] = 2;
    mapped = -14;
    assert(!prepare(&picture) && FM_XppStill_smallRefused == 1);
    mapped = 0;
    struct plane_descriptor outside = picture;
    outside.source = preview + 100 * 640;
    assert(!prepare(&outside) && FM_XppStill_smallRefused == 2);

    struct plane_descriptor wraps = picture;
    wraps.source += 80;
    assert(!prepare(&wraps) && FM_XppStill_smallRefused == 3);
    const struct plane_descriptor square = {0, preview + 80, 0, 640, 480, 240, 0};
    got = prepare(&square);                     /* 1:1 stands between side bars */
    assert(got && got[1] == 40 && !got[2] && got[3] == 240 && got[4] == 240 && got[5] == preview);
    plane(SHOT_THUMBNAIL)->source = channel[5] = thumb + 4;
    assert(!prepare(&picture));                 /* not whole cache lines */
    plane(SHOT_THUMBNAIL)->source = channel[5] = thumb;
    shot[XPP_CAPTURE_KIND_OFFSET] = 0x24;       /* DYNAMIC RANGE 400 % */
    assert(prepare(&picture));
    shot[XPP_CAPTURE_KIND_OFFSET] = 0x1d;       /* panorama */
    assert(!prepare(&picture));
    shot[XPP_CAPTURE_KIND_OFFSET] = NORMAL_CAPTURE;

    /* Later shots take free entries before they replace a waiting one. */
    memset(remembered, 0, sizeof remembered);
    struct small_preview out;
    static unsigned char other[6][0x40];
    remember_preview(shot, &picture);
    for (unsigned int i = 0; i < 6; ++i) {
        remember_preview(other[i], &picture);
        assert(preview_of(other[i], 0, &out) && !preview_of(other[i], 0, &out));
    }
    assert(!preview_of(shot, 8, &out) && preview_of(shot, 7, &out) && out.source == picture.source);
    remember_preview(shot, &picture);
    remembered[0].state |= 1u;                  /* the resize task is writing it */
    assert(!preview_of(shot, 7, &out));

    cropped = 1;
    got = prepare(&picture);
    assert(got && got[3] == 160 && got[4] == 213 && got[1] == 80 && got[2] == 13 && got[5] == preview);
    cropped = 0;
    assert(prepare(&picture));

    /* The average keeps each component's place in either packing and leaves the bars' rows alone. */
    static const unsigned int orders[] = {0x03020100u, 0x02000301u};
    for (unsigned int k = 0; k < 2; ++k) {
        unsigned int order = xpp_still_plane_order = orders[k];
        for (unsigned int i = 0; i < 153600; i += 4)
            for (unsigned int c = 0; c < 4; ++c)
                memory[i + (order >> 8 * c & 3u)] = 10 * (c + 1) + (i / 4 & 1) * 2;
        memset((void *)(uintptr_t)thumb, 0xee, 38400);
        FM_XppStill_smallFinish();
        const unsigned char *out = (void *)(uintptr_t)(thumb + 60 * 320 + 40);
        assert(out[order & 3u] == 15 && out[order >> 8 & 3u] == 17);
        assert(out[order >> 16 & 3u] == 31 && out[order >> 24 & 3u] == 41);
        assert(((unsigned char *)(uintptr_t)thumb)[6 * 320 - 1] == 0xee && ((unsigned char *)(uintptr_t)thumb)[113 * 320] == 0xee);
        assert(((unsigned char *)(uintptr_t)thumb)[6 * 320] != 0xee);
    }
    return 0;
}
