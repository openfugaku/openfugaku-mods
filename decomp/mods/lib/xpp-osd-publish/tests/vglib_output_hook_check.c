#include <assert.h>
#include <stdint.h>

#include "../publish_internal.h"
#include "xpp_osd_publish.h"
#include "xpp_osd_output.h"

int xpp_osd_publish_output_hook(uintptr_t *args);
int xpp_osd_publish_commit_hook(unsigned int *args);
int xpp_osd_publish_shown_hook(unsigned int *args);

volatile unsigned char ui_mode;
volatile unsigned short osd_current_screen;
static const unsigned char evf = 2, lcd = 1;
volatile const unsigned char *volatile vglib_current_output_descriptor = &evf;

static unsigned int window_count, playback_count, redraw_count, observed_count;
static unsigned int composite_count, commit_count, shown_count, requests;
static unsigned int width_seen, height_seen, output_seen;
static int entry_covered;

static unsigned int emitted;
static struct FM_XppOSDOutput last_output;
static void output_subscriber(const void *payload)
{
    ++emitted;
    last_output = *(const struct FM_XppOSDOutput *)payload;
}
static FM_EventCounters output_counters;
const FM_Subscriber __start_fm_ev_FM_XppOSDOutput[] = {
    { (void (*)(void))output_subscriber, &output_counters, "output host subscriber", 0 }
};
/* The host linker has no generated firmware linker script. */
#if defined(__APPLE__) && __SIZEOF_POINTER__ == 8
__asm__(".globl ___stop_fm_ev_FM_XppOSDOutput\n"
        ".set ___stop_fm_ev_FM_XppOSDOutput, ___start_fm_ev_FM_XppOSDOutput + 32");
#elif defined(__ELF__) && __SIZEOF_POINTER__ == 8
__asm__(".globl __stop_fm_ev_FM_XppOSDOutput\n"
        ".set __stop_fm_ev_FM_XppOSDOutput, __start_fm_ev_FM_XppOSDOutput + 32");
#else
#error Unsupported host subscriber layout
#endif

unsigned char disp_output_descriptor_first_byte(const volatile unsigned char *value)
{
    return *value;
}

void disp_osd_present_request(void) { ++requests; }
void xpp_osd_publish_target_request_redraw(void);

void FM_XppGL_stockPlaybackOutput(unsigned int base)
{
    assert(base == 0x1000u);
    ++playback_count;
}

int FM_XppGL_playbackEntryCovered(void)
{
    return entry_covered;
}

void FM_XppGL_stockWindowOutput(unsigned int base, unsigned int mode, unsigned int screen)
{
    assert(base == 0x1000u && mode == 3 && screen == 0);
    ++window_count;
}

void xpp_osd_publish_redraw_complete(void)
{
    assert(window_count == redraw_count + 1);
    ++redraw_count;
}

int xpp_osd_publish_on_stock_output(unsigned int mode, unsigned int destination,
                                    unsigned int output, uint16_t width, uint16_t height)
{
    assert(mode == 3 && destination == 0x1000u);
    assert(redraw_count == composite_count + 1);
    ++composite_count;
    output_seen = output;
    width_seen = width;
    height_seen = height;
    return 1;
}

void xpp_osd_publish_output_observed(unsigned int mode)
{
    assert(mode == 3 && composite_count == observed_count + 1);
    ++observed_count;
}

void xpp_osd_publish_on_frame_commit(unsigned int mode, unsigned int output)
{
    assert(mode == 3 && output == 1);
    ++commit_count;
}

void xpp_osd_publish_on_frame_shown(unsigned int mode, unsigned int output)
{
    assert(mode == 3 && output == XPP_OSD_PUBLISH_OUTPUT_UNKNOWN);
    ++shown_count;
}

int main(void)
{
    const uint16_t layer[] = {1024, 768};
    uintptr_t args[] = {0, (uintptr_t)layer, 0x1000u};
    ui_mode = 3;
    assert(xpp_osd_publish_output_hook(args) == 0);
    assert(width_seen == 1024 && height_seen == 768 && output_seen == 0);
    assert(observed_count == 1);
    assert(emitted == 1 && last_output.mode == 3 && last_output.destination == 0x1000u &&
           last_output.width == 1024 && last_output.height == 768);
    args[1] = 0;
    vglib_current_output_descriptor = &lcd;
    assert(xpp_osd_publish_output_hook(args) == 0);
    assert(width_seen == 0 && height_seen == 0 && output_seen == 1);
    assert(xpp_osd_publish_commit_hook(0) == 0 && commit_count == 1);
    vglib_current_output_descriptor = 0;
    assert(xpp_osd_publish_shown_hook(0) == 0 && shown_count == 1);
    ui_mode = 4;
    osd_current_screen = 217;
    assert(xpp_osd_publish_output_hook(args) == 0 && playback_count == 0);
    osd_current_screen = 218;
    assert(xpp_osd_publish_output_hook(args) == 0 && playback_count == 1);
    /* A page's PLAY entry cover: the staged pass presents nothing, so it must
     * not replace the playback handoff either. */
    entry_covered = 1;
    assert(xpp_osd_publish_output_hook(args) == 0 && playback_count == 1);
    entry_covered = 0;
    assert(xpp_osd_publish_output_hook(args) == 0 && playback_count == 2);
    osd_current_screen = 232;
    assert(xpp_osd_publish_output_hook(args) == 0 && playback_count == 2);
    assert(xpp_osd_publish_commit_hook(0) == 0 && commit_count == 1);
    assert(xpp_osd_publish_shown_hook(0) == 0 && shown_count == 1);
    assert(observed_count == 2);
    xpp_osd_publish_target_request_redraw();
    assert(requests == 1);
    return 0;
}
