"""What a feature's limits do to a contrast search, a phase drive and a burst drive, and where a miss sends the lens.

Stock is a second translation unit: plain memory and C twins."""
import shutil
import subprocess
from pathlib import Path

import pytest

PROVIDER = Path(__file__).resolve().parents[1] / "travel.c"
STOCK = r'''
#include <assert.h>
#include <string.h>
unsigned char ui_mode, movie_drive, input_focus_mode;
unsigned int lens_reference_context;
unsigned short lens_distance_scalars[101];
_Alignas(4) unsigned char af_search[0x1200], af_phase_control[0x500], af_burst[0x60];
unsigned int table_off, seen_context, seen_direction;
int seen_profile, seen_iris, place_override, place_calls, position_now, stock_far, stock_near, calls;
void *sent[4];
unsigned char sent_request[0x24];

unsigned int cfgstore_get8_wrapper(unsigned int key) { assert(key == 0x1a0009); return table_off; }
/* Nearer is larger; the frame of direction 0 lies 7 higher. */
int lens_table_value_to_position(unsigned int value, int profile, int iris, unsigned int context,
                                 unsigned int direction, unsigned int option)
{
    assert(!option && value);
    ++place_calls;
    seen_profile = profile;
    seen_iris = iris;
    seen_context = context;
    seen_direction = direction;
    return (place_override ? place_override : (int)(1000000 / value) + (direction ? 0 : 7)) & 0xffff;
}
int af_lens_position(void) { return position_now; }
int af_search_limits(short *farthest, short *nearest) { ++calls; *farthest = (short)stock_far; *nearest = (short)stock_near; return 0; }
int af_search_start(void *options, void *results) { assert(options && results); ++calls; return 41; }
int af_search_step(unsigned char *results, const unsigned char *plan) { (void)results; (void)plan; ++calls; return 42; }
int af_phase_start(unsigned int context) { assert(context == 77); ++calls; return 43; }
int af_phase_drive(void *done, void *stopped, void *failed, unsigned char *request)
{
    ++calls;
    sent[0] = done; sent[1] = stopped; sent[2] = failed; sent[3] = request;
    memcpy(sent_request, request, sizeof sent_request);
    return 44;
}
int af_burst_drive(void *done, unsigned char *request)
{
    ++calls;
    sent[0] = done; sent[3] = request;
    memcpy(sent_request, request, 0x10);
    return 45;
}
'''
MAIN = r'''
#include <assert.h>
#include <string.h>
#include "travel.c"

/* The provider reads this memory through const names. */
struct stock { unsigned char *ui, *movie, *mode, *search, *control, *burst; unsigned int *context; unsigned short *scalars; };
struct stock stock_memory(void);
extern unsigned int table_off, seen_context, seen_direction;
extern int seen_profile, seen_iris, place_override, place_calls, position_now, stock_far, stock_near, calls;
extern void *sent[4];
extern unsigned char sent_request[0x24];
static struct stock ram;

static unsigned int limit_near, limit_far, miss_distance;
static int asked, held, ended_focused, ended_missed, misses;
static enum FM_FocusMissPlace miss_place;
static void limits(unsigned int *nearest, unsigned int *farthest)
{
    assert(!*nearest && !*farthest);
    ++asked;
    *nearest = limit_near;
    *farthest = limit_far;
}
static void was_held(void) { ++held; }
static void ended(bool focused) { if (focused) ++ended_focused; else ++ended_missed; }
static enum FM_FocusMissPlace missed(unsigned int *distance) { ++misses; *distance = miss_distance; return miss_place; }
static const struct FM_FocusTravel all = {limits, was_held, ended, missed}, nothing;

static short far_end, near_end;
static void window(void) { far_end = near_end = 0; hook_af_search_limits_start_call()(&far_end, &near_end); }
static void refresh(void) { far_end = near_end = 0; hook_af_search_limits_refresh_call()(&far_end, &near_end); }
static bool window_is(int farthest, int nearest) { return far_end == farthest && near_end == nearest; }
static void put(unsigned char *at, int value) { *(short *)at = (short)value; }

static _Alignas(4) unsigned char results[0x200], request[0x80];
static unsigned char plan[4];
static void start(void) { assert(hook_af_search_start_call()(request, results) == 41); }
static void phase(void) { assert(hook_af_phase_start_call()(77) == 43); }
static int finish(int focused, int miss, int step)
{
    memset(results, 0, sizeof results);
    put(results + 0x8e, 321);
    results[0x192] = 5;
    results[0x190] = (unsigned char)focused;
    results[0x191] = (unsigned char)miss;
    plan[1] = (unsigned char)step;
    assert(hook_af_search_step_call()(results, plan) == 42);
    return *(short *)(results + 0x8e);
}
static int drive(int target, int direction, int moves)
{
    int a, b, c;
    memset(request, 0, sizeof request);
    put(request, target);
    request[2] = (unsigned char)direction;
    request[8] = 11;
    put(request + 0xa, 3);
    request[0x23] = (unsigned char)moves;
    assert(hook_af_phase_drive_call()(&a, &b, &c, request) == 44);
    assert(sent[0] == &a && sent[1] == &b && sent[2] == &c && sent[3] == request);
    return *(short *)sent_request;
}
static int burst(int last, int target, int direction, int moves)
{
    int a;
    memset(request, 0, sizeof request);
    put(request, target);
    request[2] = (unsigned char)direction;
    request[8] = (unsigned char)moves;
    assert((last ? hook_af_burst_last_drive_call() : hook_af_burst_drive_call())(&a, request) == 45);
    assert(sent[0] == &a && sent[3] == request);
    return *(short *)sent_request;
}

int main(void)
{
    int i;
    ram = stock_memory();
    *ram.ui = 3;
    *ram.movie = 0x21;
    *ram.mode = 1;
    *ram.context = 25;
    for (i = 0; i < 100; ++i) ram.scalars[i] = (unsigned short)(300 + 100 * i);
    ram.scalars[100] = 0xffff;
    put(ram.search + 0xe, 2);
    *(unsigned int *)(ram.search + 0x84) = 26;
    ram.search[0x5e0] = 9;
    put(ram.search + 0xd92, -50);
    put(ram.search + 0xd94, 3300);
    put(ram.burst + 0x58, 4);
    ram.burst[0x57] = 12;
    *(unsigned int *)(ram.control + 0x44) = 27;
    stock_far = -20;
    stock_near = 3000;

    /* Nobody registered, or a feature without members: stock. */
    for (i = 0; i < 2; ++i) {
        window();
        assert(window_is(-20, 3000));
        refresh();
        assert(window_is(-20, 3000));
        phase();
        start();
        assert(drive(2500, 1, 1) == 2500 && burst(0, 2500, 1, 1) == 2500);
        assert(finish(0, 1, 3) == 321 && results[0x192] == 5);
        FM_Focus_setTravel(&nothing);
    }
    assert(!place_calls && calls == 14);

    /* The window: 1 m is 1000, 2 m is 500, 4 m is 250. */
    FM_Focus_setTravel(&all);
    limit_near = 2000;
    start();
    refresh();                                          /* only the start of a search is reported */
    assert(window_is(-20, 500) && !held);
    window();
    assert(window_is(-20, 500) && held == 1);
    assert(seen_profile == 2 && seen_iris == 9 && seen_context == 26 && seen_direction == 1);
    refresh();
    assert(window_is(-20, 500) && held == 1);
    limit_far = 4000;
    window();
    assert(window_is(250, 500) && held == 1);           /* the same press */
    limit_near = 0;
    start();
    window();
    assert(window_is(250, 3000) && held == 2);
    limit_far = 0;
    start();
    window();
    assert(window_is(-20, 3000) && held == 2);
    limit_near = 300;                                   /* no nearer than the lens focuses */
    stock_near = 5000;
    window();
    assert(window_is(-20, 5000));
    stock_near = 3000;
    limit_near = 0;
    limit_far = 200;
    window();
    assert(window_is(-20, 3000));
    limit_far = 0;
    limit_near = 2000;
    stock_near = 500;                                   /* at or beyond stock's own end */
    window();
    assert(window_is(-20, 500) && held == 2);
    stock_near = 400;
    window();
    assert(window_is(-20, 400));
    stock_far = 500;
    stock_near = 900;
    window();
    assert(window_is(500, 900));
    limit_near = 4000;                                  /* limits the wrong way round do not cross the ends */
    limit_far = 2000;
    stock_far = -20;
    window();
    assert(window_is(-20, 250) && held == 3);
    stock_near = 3000;
    limit_far = 0;
    limit_near = 2000;

    /* Stock has no distances for this lens. */
    table_off = 1;
    window();
    assert(window_is(-20, 3000));
    table_off = 0;
    ram.scalars[100] = 9999;
    window();
    assert(window_is(-20, 3000));
    ram.scalars[100] = 0xffff;
    ram.scalars[0] = 0;
    window();
    assert(window_is(-20, 3000));
    ram.scalars[0] = 0xffff;
    window();
    assert(window_is(-20, 3000));
    ram.scalars[0] = 300;
    stock_far = -32768;
    stock_near = 32767;
    for (i = 0; i < 3; ++i) {
        static const int none[] = {-32768 & 0xffff, -32767 & 0xffff, 0x7fff};
        place_override = none[i];
        window();
        assert(window_is(-32768, 32767));
    }
    place_override = 0;
    stock_far = -20;
    stock_near = 3000;
    ram.search[0x11b6] = 0xc;                           /* a lens with a limiter switch */
    window();
    assert(window_is(-20, 3000));
    ram.search[0x11b6] = 1;

    /* Other modes do not ask. */
    asked = 0;
    *ram.ui = 4;
    window();
    assert(window_is(-20, 3000));
    *ram.ui = 3;
    *ram.movie = 0x2c;
    window();
    assert(window_is(-20, 3000) && drive(2500, 1, 1) == 2500);
    *ram.movie = 0x21;
    *ram.mode = 0;
    window();
    assert(window_is(-20, 3000) && burst(0, 2500, 1, 1) == 2500);
    *ram.mode = 6;
    assert(!asked);
    window();
    assert(window_is(-20, 500) && asked == 1);
    *ram.mode = 1;

    /* Phase drives: each direction has its own frame. */
    phase();
    held = 0;
    assert(drive(400, 1, 1) == 400 && !held && drive(500, 1, 1) == 500 && !held);
    assert(drive(501, 1, 1) == 500 && held == 1);
    assert(seen_profile == 3 && seen_iris == 11 && seen_context == 27 && seen_direction == 1);
    assert(drive(2500, 0, 1) == 507 && seen_direction == 0 && held == 1);
    assert(sent_request[2] == 0 && sent_request[8] == 11 && *(short *)(sent_request + 0xa) == 3);
    assert(drive(2500, 1, 0) == 2500);                  /* a request without a target */
    ram.control[0x74] = 2;
    assert(drive(2500, 1, 1) == 2500);
    ram.control[0x74] = 6;
    limit_far = 4000;
    assert(drive(100, 1, 1) == 250 && drive(300, 1, 1) == 300 && drive(-30, 0, 1) == 257);

    /* Burst drives, both kinds. */
    phase();
    held = 0;
    assert(burst(0, 2500, 1, 1) == 500 && held == 1);
    assert(seen_profile == 4 && seen_iris == 12 && seen_context == 25 && seen_direction == 1);
    assert(burst(1, 2500, 0, 1) == 507 && burst(1, 100, 1, 1) == 250 && held == 1);
    assert(burst(0, 2500, 1, 0) == 2500 && burst(0, 300, 1, 1) == 300);

    /* A miss. */
    limit_near = limit_far = 0;
    held = 0;
    position_now = 700;
    start();
    position_now = 100;
    assert(finish(0, 1, 3) == 321 && ended_missed == 1 && misses == 1 && results[0x192] == 5);     /* stock's place */
    miss_place = FM_FOCUS_MISS_BACK;
    assert(finish(0, 1, 2) == 321 && ended_missed == 1);                                           /* still searching */
    assert(finish(1, 0, 3) == 321 && ended_focused == 1 && misses == 1);
    assert(finish(0, 0, 3) == 321 && finish(1, 1, 3) == 321 && ended_focused == 1 && ended_missed == 1);
    assert(finish(0, 1, 3) == 700 && results[0x192] == 1 && results[0x191] == 1 && !results[0x190]);
    position_now = 800;                                 /* phase detection, then the search it asked for */
    phase();
    position_now = 900;
    ram.control[0x430] = 4;
    start();
    assert(finish(0, 1, 3) == 800);
    position_now = 1000;                                /* the next press starts with the search */
    start();
    assert(finish(0, 1, 3) == 1000);
    phase();                                            /* a press that phase detection finished */
    ram.control[0x430] = 1;
    position_now = 1100;
    start();
    assert(finish(0, 1, 3) == 1100);
    position_now = 5000;                                /* never past the lens's stops */
    start();
    assert(finish(0, 1, 3) == 3300);
    position_now = -4000;
    start();
    assert(finish(0, 1, 3) == -50);
    put(ram.search + 0xd92, 3300);
    assert(finish(0, 1, 3) == 321);
    put(ram.search + 0xd92, -50);
    miss_place = FM_FOCUS_MISS_DISTANCE;
    miss_distance = 4000;
    assert(finish(0, 1, 3) == 250 && results[0x192] == 1 && seen_profile == 2 && seen_iris == 9 && seen_context == 26);
    miss_distance = 0;
    assert(finish(0, 1, 3) == 321 && results[0x192] == 5);
    miss_distance = 4000;
    place_override = 0x7fff;
    assert(finish(0, 1, 3) == 321 && results[0x192] == 5);
    place_override = 0;
    table_off = 1;
    assert(finish(0, 1, 3) == 321);
    table_off = 0;
    for (i = 0; i < 8; ++i) {                           /* 1 to 4 is single AF */
        *ram.mode = (unsigned char)i;
        misses = ended_missed = 0;
        assert(finish(0, 1, 3) == (i >= 1 && i <= 4 ? 250 : 321) && misses == (i >= 1 && i <= 4) && ended_missed == misses);
    }
    *ram.mode = 2;
    *ram.movie = 0x2c;
    assert(finish(0, 1, 3) == 321);
    assert(!held);
    return 0;
}
'''
MEMORY = r'''
struct stock { unsigned char *ui, *movie, *mode, *search, *control, *burst; unsigned int *context; unsigned short *scalars; };
struct stock stock_memory(void);
struct stock stock_memory(void)
{
    return (struct stock){&ui_mode, &movie_drive, &input_focus_mode, af_search, af_phase_control, af_burst,
                          &lens_reference_context, lens_distance_scalars};
}
'''


def test_travel(tmp_path):
    compiler = shutil.which("cc")
    if not compiler:
        pytest.skip("needs a host C compiler")
    main, stock, program = tmp_path / "main.c", tmp_path / "stock.c", tmp_path / "main"
    main.write_text(MAIN)
    stock.write_text(STOCK + MEMORY)
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", f"-I{PROVIDER.parent / 'tests/stubs'}",
                    f"-I{PROVIDER.parent}", "-o", program, main, stock], check=True)
    subprocess.run([program], check=True)
