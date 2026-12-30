/* leased/resize.c on the host, driven in stock's order (traced on the emulator, X-T20 2.11):
 * the look reaches a shot's small pictures in every drive, and no plane is processed twice. */
#include <assert.h>
#include <string.h>
#include <sys/mman.h>
#include "xpp_still.h"
#include "xpp_still_resize.h"
#include "fm_still_queries.h"
#include "fm_caches.h"

struct plane_descriptor { unsigned int format, source, bytes, pitch_bytes, width_bytes, height, flags; };
extern unsigned int FM_XppStill_resize(const unsigned char *, const struct plane_descriptor *, struct plane_descriptor *,
                                       void *, unsigned int, unsigned int, unsigned int, unsigned int);
extern unsigned int FM_XppStill_resizeRaf(const unsigned char *, const struct plane_descriptor *, struct plane_descriptor *,
                                          void *, unsigned int, unsigned int, unsigned int, unsigned int);
extern unsigned int FM_XppStill_encode(const unsigned char *, const unsigned char *, const struct plane_descriptor *,
                                       void *, unsigned char *, void *);

enum { SINGLE = 0, CL = 1, ISO_BRACKET = 8, JPEG = 0, RAW = 1, RAW_AND_JPEG = 2, PRIMARY = 0x80000000u };
enum { AT_PREVIEW = 0xe0, AT_THUMBNAIL = 0x118, AT_RAF_THUMBNAIL = 0x134, AT_RAF_PREVIEW = 0xfc, AT_PRIMARY = 0x70 };

volatile unsigned char ui_mode = 3, input_ccd_raw[1];
volatile unsigned int xpp_still_plane_order = 0x03020100u;
unsigned char record_still_metadata[0x400];

static unsigned char *shot;
static int cropped;
/* The look, by picture: runs on the primary, and what each stock call then read. */
static int full_runs, small_runs, primary_done, preview_done;
static int raf_preview, preview, thumbnail, main_jpeg;

int xpp_still_mapped_rw(unsigned int a, unsigned int n) { (void)a; (void)n; return 0; }
int (FM_Caches_transfer)(const void *p, unsigned int n, enum FM_CachesKind k, enum FM_CachesFlags f)
{
    (void)p; (void)n; (void)k; (void)f;
    return 0;
}
bool FM_XppStillSavedWindow(uint32_t x, uint32_t y, uint32_t w, uint32_t h, FM_StillRect *out)
{
    (void)x; (void)y;
    *out = (FM_StillRect){w / 4, 0, w / 2, h};
    return cropped;
}
/* chain.c's entry: a cropped picture waits for its own begin. */
unsigned int FM_XppStill_runResize(const unsigned int channel[6], const unsigned char *s)
{
    assert(s == shot && channel[5] == PRIMARY && channel[3] == 6000);
    if (cropped)
        return 0;
    ++full_runs;
    primary_done = 1;
    return FM_XPP_STILL_RESIZE_OWNED | 1u;
}
unsigned int record_resize_plane_wait(const unsigned char *s, const struct plane_descriptor *source, struct plane_descriptor *out,
                                      void *w, unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    (void)s; (void)w; (void)a; (void)b; (void)c; (void)d;
    if (source->source == PRIMARY)
        *(out->height == 1280 ? &raf_preview : &preview_done) = primary_done;
    return 5;
}
/* xpp_still_begin's part, then the encoder. */
unsigned int preview_jpeg_encode_wait(const unsigned char *s, const unsigned char *kind, const struct plane_descriptor *source,
                                      void *out, unsigned char *status, void *result)
{
    (void)out; (void)status; (void)result;
    static _Alignas(4) unsigned char other[0x100];
    int main_still = source == (const void *)(s + AT_PRIMARY);
    unsigned char *request = main_still ? record_still_metadata + 0x54 : other;
    unsigned int *channel = (void *)(request + 0xa0);
    channel[0] = source->pitch_bytes / 2;
    channel[1] = channel[2] = 0;
    channel[3] = source->width_bytes / 2;
    channel[4] = source->height;
    channel[5] = source->source;
    request[0xc] = kind[0] == 0;
    request[0xd8] = 4;
    const unsigned char *named;
    const unsigned int *small = FM_XppStill_smallPrepare(request, &named);
    if (small) {
        assert(named == shot && kind[0] == 1 && kind[1] == 1);
        ++small_runs;
        assert(!preview_done);
        preview_done = 1;
        FM_XppStill_smallFinish();
    }
    if (main_still) {
        if (!FM_XppStill_takeResize(request)) {
            ++full_runs;
            primary_done = 1;
        }
        main_jpeg = primary_done;
    } else if (kind[1] == 1) {
        *(kind[0] == 2 ? &preview : &thumbnail) = preview_done;
    }
    return 9;
}

static void encode(unsigned int at, unsigned char type, unsigned char subtype)
{
    unsigned char kind[8] = {type, subtype, 0x92, 1}, status = 0;
    assert(FM_XppStill_encode(shot, kind, (void *)(shot + at), 0, &status, 0) == 9);
}

static void take(unsigned int drive, unsigned int quality)
{
    full_runs = small_runs = primary_done = preview_done = raf_preview = preview = thumbnail = main_jpeg = 0;
    shot[XPP_STILL_CAPTURE_DRIVE_OFFSET] = drive;
    input_ccd_raw[0] = quality;
    ++*(unsigned short *)(shot + 0x2c);
    _Alignas(4) unsigned char record[0x20] = {0};
    *(unsigned short *)record = *(unsigned short *)(shot + 0x2c);
    record[2] = 0x21;
    *(unsigned int *)(record + 0xc) = PRIMARY;
    extern void FM_XppStill_newPlane(unsigned int, unsigned int, unsigned int, unsigned int);
    unsigned char *low = shot + 0x800;
    memcpy(low, record, sizeof record);
    FM_XppStill_newPlane((unsigned int)(unsigned long)low, 0, 0, 0);

    struct plane_descriptor source = *(struct plane_descriptor *)(shot + AT_PRIMARY);
    if (quality != JPEG)
        FM_XppStill_resizeRaf(shot, &source, (void *)(shot + AT_RAF_PREVIEW), 0, 0, 2, 0, 0);
    if (quality == RAW)
        return;
    struct plane_descriptor picture = *(struct plane_descriptor *)(shot + AT_PREVIEW);
    picture.source += 13 * 640;
    picture.height = 213;
    assert(FM_XppStill_resize(shot, &source, &picture, 0, 0, 2, 0, 0) == 5);
    if (quality == RAW_AND_JPEG) {
        encode(AT_RAF_THUMBNAIL, 1, 2);
        encode(AT_RAF_PREVIEW, 0, 2);
    }
    encode(AT_THUMBNAIL, 1, 1);
    encode(AT_PREVIEW, 2, 1);
    encode(AT_PRIMARY, 0, 1);
    /* Always: one run on the main JPEG's plane, and the look on all three pictures. */
    assert(full_runs == 1 && main_jpeg && preview && thumbnail);
}

int main(void)
{
    /* Stock's descriptors hold 32-bit addresses. */
    unsigned char *low = mmap((void *)0x20000000, 0x50000, PROT_READ | PROT_WRITE,
                              MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    assert(low == (void *)0x20000000);
    shot = low + 0x40000;
    shot[XPP_CAPTURE_KIND_OFFSET] = XPP_CAPTURE_KIND_NORMAL;
    *(struct plane_descriptor *)(shot + AT_PRIMARY) = (struct plane_descriptor){1, PRIMARY, 48000000, 12000, 12000, 4000, 0};
    *(struct plane_descriptor *)(shot + AT_PREVIEW) = (struct plane_descriptor){0, 0x20000000, 153600, 640, 640, 240, 0};
    *(struct plane_descriptor *)(shot + AT_THUMBNAIL) = (struct plane_descriptor){0, 0x20030000, 38400, 320, 320, 120, 0};
    *(struct plane_descriptor *)(shot + AT_RAF_THUMBNAIL) = (struct plane_descriptor){0, 0x2003a000, 38400, 320, 320, 120, 0};
    *(struct plane_descriptor *)(shot + AT_RAF_PREVIEW) = (struct plane_descriptor){0, 0x30000000, 4915200, 3840, 3840, 1280, 0};

    /* Single frame: one run before the first resize; the RAF's preview shares it. */
    take(SINGLE, JPEG);
    assert(!small_runs);
    take(SINGLE, RAW_AND_JPEG);
    assert(!small_runs && raf_preview);
    take(SINGLE, RAW);
    assert(!full_runs && !raf_preview);
    /* Bursts, brackets and crops: the full run stays at the main JPEG's begin, the preview has its own. */
    for (unsigned int quality = JPEG; quality <= RAW_AND_JPEG; quality += 2) {
        take(CL, quality);
        assert(small_runs == 1 && !raf_preview);
        take(ISO_BRACKET, quality);
        assert(small_runs == 1);
    }
    cropped = 1;
    take(SINGLE, JPEG);
    assert(small_runs == 1);
    take(SINGLE, RAW_AND_JPEG);
    assert(small_runs == 1);
    cropped = 0;
    take(SINGLE, JPEG);
    assert(!small_runs);
    return 0;
}
