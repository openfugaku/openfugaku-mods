/* Host checks of lib/live-frames' request order, against a provider that
 * records each request and is answered by the test. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_live_frames.h"
#include "fm_live_frames_provider.h"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n  requests: %s\n", __FILE__, __LINE__, #condition, requests); \
            exit(1); \
        } \
    } while (0)

/* One letter per request, in order: Z size, S start, T stop, H host control,
 * C camera control, F fetch, D discard. */
static char requests[256];
static unsigned int open_requests;
static uint32_t size_width, size_height;
static unsigned int frames, release_in_callback;
static const uint8_t *frame_chunk;
static uint32_t frame_bytes, frame_count;

static void request(char letter)
{
    size_t n = strlen(requests);
    CHECK(n + 1 < sizeof requests);
    CHECK(open_requests == 0);          /* one request at a time */
    requests[n] = letter;
    requests[n + 1] = 0;
    open_requests++;
}

int FM_LiveFramesProvider_size(uint32_t width, uint32_t height)
{
    if (width != 1024 && width != 640)
        return 0;
    size_width = width;
    size_height = height;
    request('Z');
    return 1;
}
void FM_LiveFramesProvider_start(void) { request('S'); }
void FM_LiveFramesProvider_stop(void) { request('T'); }
void FM_LiveFramesProvider_control(int host) { request(host ? 'H' : 'C'); }
void FM_LiveFramesProvider_fetch(void) { request('F'); }
void FM_LiveFramesProvider_discard(void) { request('D'); }

/* The provider's look at whether the camera is ready: no request, so it is
 * counted beside them. */
static unsigned int awaits;
static int cannot_tell;
int FM_LiveFramesProvider_awaitReady(void)
{
    CHECK(open_requests == 0 && FM_LiveFrames_providerRefused());
    awaits++;
    return !cannot_tell;
}

static void done(uint32_t result)
{
    CHECK(open_requests == 1);
    open_requests = 0;
    FM_LiveFrames_providerDone(result);
}

static const uint8_t picture[2][8] = {{0xff, 0xd8, 1, 2, 3, 4, 5, 6}, {7, 8, 9, 10, 11, 12, 0xff, 0xd9}};
static const uint8_t *const chunks[2] = {picture[0], picture[1]};
static const uint32_t sizes[2] = {8, 8};

static void give_frame(int ok)
{
    CHECK(open_requests == 1);
    open_requests = 0;
    FM_LiveFrames_providerFrame(chunks, sizes, 2, ok);
}

static void on_frame(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count)
{
    frames++;
    frame_chunk = chunk[0];
    frame_bytes = bytes[0] + bytes[1];
    frame_count = count;
    if (release_in_callback)
        FM_LiveFrames_release();
}

static void expect(const char *wanted)
{
    CHECK(!strcmp(requests, wanted));
}

static void clear(void)
{
    requests[0] = 0;
}

/* From idle to waiting for a frame, with the start refused once. */
static void start_refused_once(uint32_t width, uint32_t height)
{
    clear();
    FM_LiveFrames_start(width, height, on_frame);
    expect("Z");
    CHECK(size_width == width && size_height == height);
    done(0);
    expect("ZS");
    done(0x80000008u);              /* the camera has control */
    expect("ZSH");
    done(0);
    expect("ZSHS");
    done(0);
    expect("ZSHS");                 /* waiting for a frame */
    CHECK(!FM_LiveFrames_idle());
}

static void stop_from_waiting(void)
{
    clear();
    FM_LiveFrames_stop();
    expect("T");
    done(0);
    expect("TC");                   /* control goes back after every stop */
    done(0);
    expect("TC");
    CHECK(FM_LiveFrames_idle());
}

/* A start refused at the request for control: nothing is open, the client's
 * wish stands and the provider was asked to say when the camera is ready. */
static void start_refused_control(uint32_t width, uint32_t height)
{
    unsigned int before = awaits;
    clear();
    FM_LiveFrames_start(width, height, on_frame);
    done(0);
    done(0x80000008u);
    done(0x80000008u);
    expect("ZSH");
    CHECK(awaits == before + 1 && FM_LiveFrames_providerRefused() && !FM_LiveFrames_idle());
    CHECK(!FM_LiveFrames_providerExpecting());
}

/* The start's last allowed request for control, open and not answered. */
static void last_control_request(uint32_t width, uint32_t height)
{
    start_refused_control(width, height);
    for (unsigned int i = 0; i < 4; i++) {
        clear();
        FM_LiveFrames_providerReady(1);
        done(0);
        done(0x80000008u);
        expect("ZSH");
        if (i < 3)
            done(0x80000008u);
    }
}

/* The client stops or starts again while a request is open that the camera then refuses. */
static void refused_while_client_changed_its_mind(void)
{
    unsigned int before, i;

    /* a stop during the request for control: over at once, the camera is not looked at and not asked again */
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    done(0);
    done(0x80000008u);
    before = awaits;
    FM_LiveFrames_stop();
    done(0x80000008u);
    CHECK(awaits == before && FM_LiveFrames_idle() && !FM_LiveFrames_providerRefused());
    FM_LiveFrames_providerReady(1);
    expect("ZSH");

    /* a new start during the last request the old one had: asked for at its own size, with all its tries */
    last_control_request(1024, 768);
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    expect("");
    done(0x80000008u);
    expect("Z");
    CHECK(size_width == 640 && !FM_LiveFrames_idle());
    before = awaits;
    for (i = 0; i < 4; i++) {
        done(0);
        done(0x80000008u);
        done(0x80000008u);
        CHECK(awaits == before + 1 + i && FM_LiveFrames_providerRefused());
        FM_LiveFrames_providerReady(1);
    }
    done(0);
    done(0);
    CHECK(FM_LiveFrames_providerExpecting());
    stop_from_waiting();

    /* a new start and then a stop: the stop is the last word */
    last_control_request(1024, 768);
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    FM_LiveFrames_stop();
    done(0x80000008u);
    expect("");
    CHECK(FM_LiveFrames_idle());

    /* the same two during the request for the size: live view is not started for a client that has gone,
     * nor at the size of the start before */
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    before = awaits;
    FM_LiveFrames_stop();
    done(0x80000008u);
    CHECK(awaits == before && FM_LiveFrames_idle());
    expect("Z");
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    for (i = 0; i < 4; i++) {
        done(0x80000008u);
        FM_LiveFrames_providerReady(1);
    }
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    done(0x80000008u);
    expect("Z");
    CHECK(size_width == 640);
    done(0);
    done(0);
    stop_from_waiting();

    /* a new start during a start that is refused although the host has control: it follows once control is back */
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    done(0);
    done(1);
    done(0);
    expect("ZSHS");
    FM_LiveFrames_start(640, 480, on_frame);
    done(1);
    expect("ZSHSC");
    done(0);
    expect("ZSHSCZ");
    CHECK(size_width == 640);
    done(0);
    done(0);
    stop_from_waiting();
}

static void refused_starts(void)
{
    unsigned int before, i;

    /* the camera is busy for a moment: once ready it is asked for everything again, and gives the control */
    start_refused_control(1024, 768);
    FM_LiveFrames_providerAnnounced();
    FM_LiveFrames_release();
    FM_LiveFrames_providerDone(0);      /* an answer nothing is waiting for */
    expect("ZSH");
    clear();
    FM_LiveFrames_providerReady(1);
    expect("Z");
    CHECK(size_width == 1024 && !FM_LiveFrames_providerRefused());
    FM_LiveFrames_providerReady(1);     /* told twice: nothing more is asked */
    FM_LiveFrames_providerReady(0);
    expect("Z");
    done(0);
    done(0x80000008u);
    done(0);
    expect("ZSHS");
    done(0);
    CHECK(FM_LiveFrames_providerExpecting());
    stop_from_waiting();

    /* it goes on refusing: asked four more times, then left alone, and live view was never started without control */
    before = awaits;
    start_refused_control(1024, 768);
    for (i = 0; i < 4; i++) {
        CHECK(awaits == before + 1 + i);
        clear();
        FM_LiveFrames_providerReady(1);
        done(0);
        done(0x80000008u);
        done(0x80000008u);
        expect("ZSH");
    }
    CHECK(awaits == before + 4 && FM_LiveFrames_idle() && !FM_LiveFrames_providerRefused());
    FM_LiveFrames_providerReady(1);
    expect("ZSH");
    /* and the next start has as many tries as the first */
    before = awaits;
    start_refused_control(1024, 768);
    CHECK(awaits == before + 1);

    /* the camera stays busy (a photo): the provider says so and the start is over */
    clear();
    FM_LiveFrames_providerReady(0);
    expect("");
    CHECK(FM_LiveFrames_idle());

    /* the provider cannot tell: over at once */
    cannot_tell = 1;
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    done(0);
    done(0x80000008u);
    done(0x80000008u);
    expect("ZSH");
    CHECK(FM_LiveFrames_idle() && !FM_LiveFrames_providerRefused());
    cannot_tell = 0;

    /* a stop while it waits ends it, and nothing is given back: nothing was taken */
    start_refused_control(1024, 768);
    clear();
    FM_LiveFrames_stop();
    CHECK(FM_LiveFrames_idle() && !FM_LiveFrames_providerRefused());
    FM_LiveFrames_providerReady(1);
    expect("");

    /* so does the cable */
    start_refused_control(1024, 768);
    clear();
    FM_LiveFrames_reset();
    CHECK(FM_LiveFrames_idle() && !FM_LiveFrames_providerRefused());
    FM_LiveFrames_providerReady(1);
    expect("");

    /* a new start while it waits is a start of its own, at its own size; the old one's word comes to nothing */
    start_refused_control(1024, 768);
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    expect("Z");
    CHECK(size_width == 640);
    FM_LiveFrames_providerReady(1);
    expect("Z");
    done(0);
    done(0);
    expect("ZS");
    stop_from_waiting();

    /* a refused size: asked again, so the frames have the size the client asked for */
    before = awaits;
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    done(0x80000008u);
    expect("Z");
    CHECK(awaits == before + 1 && FM_LiveFrames_providerRefused());
    FM_LiveFrames_providerReady(1);
    expect("ZZ");
    done(0);
    done(0);
    expect("ZZS");
    stop_from_waiting();

    /* a size the camera never takes: the frames flow at the camera's own */
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    for (i = 0; i < 4; i++) {
        done(1);
        FM_LiveFrames_providerReady(1);
    }
    done(1);
    expect("ZZZZZS");
    done(0);
    stop_from_waiting();

    refused_while_client_changed_its_mind();
}

int main(void)
{
    /* nothing happens before a start; stray answers and announcements are ignored */
    CHECK(FM_LiveFrames_idle() && !FM_LiveFrames_providerExpecting());
    FM_LiveFrames_providerAnnounced();
    FM_LiveFrames_providerDone(0);
    FM_LiveFrames_release();
    FM_LiveFrames_stop();
    expect("");

    /* start, three frames, stop */
    start_refused_once(1024, 768);
    for (unsigned int i = 0; i < 3; i++) {
        clear();
        CHECK(FM_LiveFrames_providerExpecting());
        FM_LiveFrames_providerAnnounced();
        expect("F");
        CHECK(!FM_LiveFrames_providerExpecting());
        give_frame(1);
        CHECK(frames == i + 1 && frame_chunk == picture[0] && frame_bytes == 16 && frame_count == 2);
        expect("F");                /* lent: nothing is asked until the client releases */
        FM_LiveFrames_providerAnnounced();
        expect("F");
        FM_LiveFrames_release();
        expect("FD");
        FM_LiveFrames_release();    /* a second release asks nothing */
        expect("FD");
        done(0);
        expect("FD");
    }
    stop_from_waiting();

    /* a start that works at once takes no control, and still returns it after the stop */
    clear();
    FM_LiveFrames_start(640, 480, on_frame);
    done(0);
    done(0);
    expect("ZS");
    stop_from_waiting();

    /* refused twice: give up, give control back, stay idle */
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    done(0);
    done(1);
    done(0);
    done(1);
    expect("ZSHSC");
    done(0);
    expect("ZSHSC");
    CHECK(FM_LiveFrames_idle());

    /* a size the camera does not have starts nothing */
    clear();
    FM_LiveFrames_start(1920, 1080, on_frame);
    expect("");
    CHECK(FM_LiveFrames_idle());

    /* a frame announced before the start is answered is fetched once it is */
    clear();
    FM_LiveFrames_start(1024, 768, on_frame);
    done(0);
    CHECK(FM_LiveFrames_providerExpecting());
    FM_LiveFrames_providerAnnounced();
    expect("ZS");
    done(0);
    expect("ZSF");
    /* the camera cannot give the frame: it is given back and the next one awaited */
    give_frame(0);
    expect("ZSFD");
    done(0);
    expect("ZSFD");

    /* the client releases inside its callback (a frame it cannot use) */
    clear();
    release_in_callback = 1;
    frames = 0;
    FM_LiveFrames_providerAnnounced();
    give_frame(1);
    CHECK(frames == 1);
    expect("FD");
    done(0);
    release_in_callback = 0;

    /* stop while the client holds a frame: give it back, stop, return control */
    clear();
    FM_LiveFrames_providerAnnounced();
    give_frame(1);
    FM_LiveFrames_stop();
    expect("FD");
    done(0);
    expect("FDT");
    done(0);
    done(0);
    expect("FDTC");
    CHECK(FM_LiveFrames_idle());

    /* a new start while frames run (the host chose another size): stop first, then start at the new size */
    start_refused_once(1024, 768);
    clear();
    FM_LiveFrames_providerAnnounced();
    give_frame(1);
    FM_LiveFrames_start(640, 480, on_frame);
    expect("FD");
    done(0);
    expect("FDT");
    done(0);
    expect("FDTC");
    done(0);
    expect("FDTCZ");
    CHECK(size_width == 640 && size_height == 480);
    done(0);
    done(0);
    expect("FDTCZS");

    /* stop and start again while the stop is still being answered: one more start follows, nothing is doubled */
    clear();
    FM_LiveFrames_stop();
    expect("T");
    FM_LiveFrames_start(1024, 768, on_frame);
    FM_LiveFrames_stop();
    FM_LiveFrames_start(1024, 768, on_frame);
    expect("T");
    done(0);
    done(0);
    expect("TCZ");
    done(0);
    done(0);
    expect("TCZS");

    /* a frame fetched while the client stopped is given back without being lent */
    clear();
    frames = 0;
    FM_LiveFrames_providerAnnounced();
    FM_LiveFrames_stop();
    expect("F");
    give_frame(1);
    CHECK(frames == 0);
    expect("FD");
    done(0);
    done(0);
    done(0);
    expect("FDTC");
    CHECK(FM_LiveFrames_idle());

    /* the cable is pulled in mid-frame: reset forgets the open request and asks nothing */
    start_refused_once(1024, 768);
    clear();
    FM_LiveFrames_providerAnnounced();
    expect("F");
    FM_LiveFrames_reset();
    open_requests = 0;
    CHECK(FM_LiveFrames_idle());
    FM_LiveFrames_providerFrame(chunks, sizes, 2, 1);   /* a late answer is ignored */
    FM_LiveFrames_providerDone(0);
    expect("F");
    /* and the next connection starts clean */
    clear();
    start_refused_once(640, 480);
    stop_from_waiting();

    refused_starts();

    puts("live-frames host checks ok");
    return 0;
}
